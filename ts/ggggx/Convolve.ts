import type { WorkMeter } from "../ggg/Work"
import Matrix from "../ggg/Matrix"
import Sample, { pick } from "./Sample"
import { OperatorApply } from "./Operators"
import { DimIterate } from "../ggg/Dim"
import { ClipBox } from "./Regions"
import { Edge, Filter } from "./GXLanguage"
import NamedList from "../ggg/NamedList"
import { EnumValue } from "../ggg/EnumRepository"

//
// MatrixConvolve: slide a KERNEL buffer over a SOURCE buffer and write one
// reduced value per DESTINATION cell. The kernel is an ordinary matrix register;
// its dims are the kernel size per spatial axis, and kernel axes past its own
// rank count as size 1 (so a [3] kernel is a pass along axis 0 and a [1,3]
// kernel a pass along axis 1 -- two of them make a separable filter).
//
// Correlation, not flipped convolution: the source cell read for kernel tap t is
// dest + t - anchor, so an asymmetric kernel reads the way it is written.
//
// Modes (reduction over the taps; every mode uses w * v per tap and skips taps
// whose weight is 0, so a 0/1 kernel works as a shape mask):
//   add        -- weighted sum (default)
//   normalized -- weighted sum divided by the summed weight of the taps that
//                 took part (so edges renormalize under the zero edge)
//   min / max  -- extremes of the weighted taps (flat erode / dilate with a
//                 0/1 kernel)
//
// Edges reuse the sampler's per-axis rules, except that `zero` means ABSENT:
// a tap outside the source on a zero-edge axis takes no part at all. For `add`
// that is the same as reading 0; for the other modes it keeps the outside from
// dragging the result (darkened blur edges, borders pinned to 0 by min).
//
// A destination cell where no tap took part (or, in normalized mode, where the
// taps that did have zero total weight) gets 0.
//

export type ConvolveMode = "add" | "normalized" | "min" | "max"
export const ConvolveModes = new NamedList<EnumValue>( [
  { index: 0, name: "add", description: "Weighted sum of taps." },
  { index: 1, name: "normalized", description: "Weighted sum divided by the weight of the taps that took part." },
  { index: 2, name: "min", description: "Minimum of weighted taps." },
  { index: 3, name: "max", description: "Maximum of weighted taps." },
] )

export function resolveConvolveMode( mode: string | number | undefined ): ConvolveMode | undefined {
  if ( mode === undefined ) return "add"
  return ConvolveModes.get( mode )?.name as ConvolveMode | undefined
}

export interface ConvolveOptions {
  dimension?: number          // leading channel-dim count (default 0)
  mode?: ConvolveMode | string | number
  anchor?: number[]           // kernel cell over each dest cell (default floor(size/2))
  offset?: number[]           // dest region offset (spatial)
  size?: number[]             // dest region size (spatial)
  operator?: string | number  // combine the result into the dest cell (Q)
  edges?: string[]            // per-axis edge (E): loop/hold/mirror/zero
  meter?: WorkMeter   // the machine's work limit; past it the command stops part way
}

// Why a convolve cannot run, or undefined when it can. Checked before any write
// so a refused command leaves the destination untouched.
export function convolveProblem( dest: Matrix, source: Matrix, kernel: Matrix, options: ConvolveOptions = {} ): string | undefined {
  if ( dest === source ) return "destination is the source"
  if ( dest === kernel ) return "destination is the kernel"
  if ( dest.isText || source.isText || kernel.isText ) return "a buffer holds text"
  const mode = resolveConvolveMode( options.mode )
  if ( !mode ) return "unknown mode"
  // D counts the leading channel axes: a negative count is not a count, and
  // past the end there are no spatial axes left (rank would go negative and
  // the driver sizes arrays from it).
  const dimension = options.dimension ?? 0
  if ( !( dimension >= 0 && dimension <= dest.dim.length ) ) return "dimension out of range"
  const rank = dest.dim.length - dimension
  for ( let a = rank; a < kernel.dim.length; a++ )
    if ( kernel.dim[a] > 1 ) return "kernel has more axes than the destination"
  if ( mode === "normalized" ) {
    let total = 0
    for ( let i = 0; i < kernel.data.length; i++ ) total += kernel.readIndex( i, 0 )
    if ( total === 0 ) return "normalized kernel weights sum to 0"
  }
  return undefined
}

export function Convolve( dest: Matrix, source: Matrix, kernel: Matrix, options: ConvolveOptions = {} ): void {
  const dimension = options.dimension ?? 0
  // Out-of-range channel dims are a no-op, not a crash (see Blit()).
  if ( !( dimension >= 0 && dimension <= dest.dim.length ) ) return
  const mode = resolveConvolveMode( options.mode ) ?? "add"
  const operator = options.operator ?? "set"
  const { edges, meter } = options

  const rank = dest.dim.length - dimension
  // The source may have fewer axes than the destination; a missing one is 1.
  const destSpatial = dest.dim.slice( dimension )
  const srcSpatial = destSpatial.map( ( _, a ) => source.dim[ dimension + a ] ?? 1 )
  const kernelRank = kernel.dim.length
  const kdim: number[] = []
  for ( let a = 0; a < rank; a++ ) kdim[a] = Math.max( 1, kernel.dim[a] ?? 1 )
  const anchor = kdim.map( ( k, a ) => options.anchor?.[a] ?? Math.floor( k / 2 ) )
  const zeroEdge = srcSpatial.map( ( _, a ) => pick( edges, a, Edge.Repeat ) === Edge.Zero )

  const region = ClipBox( destSpatial, options.offset, options.size )
  if ( !region ) return
  const { offset, size } = region
  const channelPrefix = new Array( dimension ).fill( 0 )
  let channels = 1
  for ( let d = 0; d < dimension; d++ ) channels *= dest.dim[d]
  if ( channels < 1 ) channels = 1
  const init = mode === "min" ? Infinity : mode === "max" ? -Infinity : 0

  // Read the kernel once: the taps with a non-zero weight, and their offsets
  // from the anchor.
  if ( meter && !meter.spend( kernel.size ) ) return
  const taps: { w: number, shift: number[] }[] = []
  for ( const tap of DimIterate( kdim ) ) {
    const w = kernel.read( tap.slice( 0, kernelRank ), 0 ) as number
    if ( w === 0 ) continue
    taps.push( { w, shift: tap.map( ( t, a ) => t - anchor[a] ) } )
  }

  for ( const cell of DimIterate( size ) ) {
    if ( meter && !meter.spend( channels ) ) return
    const destCoord = cell.map( ( v, a ) => v + ( offset[a] || 0 ) )
    const acc = new Array( channels ).fill( init )
    let weight = 0
    let took = false

    for ( const { w, shift } of taps ) {
      if ( meter && !meter.spend( channels ) ) return
      const src = destCoord.map( ( v, a ) => v + shift[a] )
      let absent = false
      for ( let a = 0; a < rank; a++ ) {
        if ( zeroEdge[a] && ( src[a] < 0 || src[a] >= srcSpatial[a] ) ) { absent = true; break }
      }
      if ( absent ) continue

      const sampled = Sample( source, channelPrefix.concat( src ), {
        dimension, filter: [ Filter.Nearest ], edges, pixelCoordinates: true,
      } )
      took = true
      weight += w
      for ( let i = 0; i < channels; i++ ) {
        const t = w * ( sampled[i] ?? 0 )
        if ( mode === "min" ) acc[i] = Math.min( acc[i], t )
        else if ( mode === "max" ) acc[i] = Math.max( acc[i], t )
        else acc[i] += t
      }
    }

    for ( let i = 0; i < channels; i++ ) {
      if ( !took ) acc[i] = 0
      else if ( mode === "normalized" ) acc[i] = weight === 0 ? 0 : acc[i] / weight
    }

    const destPos = channelPrefix.concat( destCoord )
    for ( let ch = 0; ch < channels; ch++ ) {
      if ( dimension > 0 ) destPos[0] = ch   // (single leading channel axis, as Blit)
      const current = dest.read( destPos, 0 ) as number
      dest.write( OperatorApply( operator, current, acc[ch] ), destPos )
    }
  }
}

export default Convolve
