import Matrix from "../ggg/Matrix"
import Sample from "./Sample"
import type { WorkMeter } from "../ggg/Work"
import { OperatorApply } from "./Operators"
import { DimIterate } from "../ggg/Dim"
import { ClipBox } from "./Regions"
import { isString } from "../common/util"
import NamedList from "../ggg/NamedList"
import { EnumValue } from "../ggg/EnumRepository"

//
// MatrixBlit: copy from a source matrix into a destination through a spatial
// transform, by INVERSE mapping -- iterate destination cells, map each to a
// source coordinate, sample the source there, and combine into the destination.
// Inverse mapping is hole-free. Sampling (interpolation, edge/coord modes,
// channels) is delegated to Sample (./Sample.ts).
//
// The general transform path is affine: `mode` says how the flat `matrix` (M)
// coefficients fill the internal rank x (rank+1) matrix, which takes a
// destination cell to a source PIXEL. It multiplies before it divides, so a
// position that is a whole pixel comes out as one: going through 0..1 and back
// lands just below it, and the sampler's floor then takes the cell before.
// `offset` only adds, so it bypasses that path. The rank is
// the destination's spatial rank ( dim.length - dimension ); `dimension` is the
// count of leading channel dims (0 = single-channel, all axes spatial).
//
// Modes (M reused per mode):
//   box (default) -- M = a source rectangle, min,max pairs per axis in SOURCE
//                    PIXEL coords; the rect is stretched to fill the dest.
//                    Omitted pair/value defaults to the full source [0,dim], so
//                    the default box is an identity copy. Subsumes scale+translate.
//   map           -- M is (srcAxis, min, max) triples, positional by DEST axis:
//                    dest axis k samples SOURCE axis srcAxis over [min,max]. Lets
//                    axes swap (transpose / rotate) and generalizes box (box ==
//                    each axis at its own position). Unspecified dest axes stay
//                    identity.
//   affine        -- M = the general rank x (rank+1) matrix (rotation/shear/...).
//   offset        -- M = a per-axis SOURCE lookup offset in PIXEL coords:
//                    source[a] = dest[a] + M[a]. No scale; omitted axes are zero.
//
// (An identity copy is just the default box, so there is no separate identity
// mode.) Non-affine / arbitrary warp is a separate (future) command.
//

export type BlitMode = "box" | "affine" | "map" | "offset"
export const BlitModes = new NamedList<EnumValue>( [
  { index: 0, name: "box", description: "Map a source pixel rectangle across the destination." },
  { index: 1, name: "affine", description: "Apply a homogeneous affine transform." },
  { index: 2, name: "map", description: "Map destination axes to source ranges." },
  { index: 3, name: "offset", description: "Add exact source pixel offsets." },
] )

export function resolveMode( mode: string | number | undefined ): BlitMode {
  if ( typeof mode === "number" ) return ( BlitModes.get( mode )?.name as BlitMode ) ?? "box"
  if ( isString( mode ) ) return mode as BlitMode
  return "box"
}

export interface BlitOptions {
  dimension?: number              // leading channel-dim count (default 0)
  mode?: BlitMode | string | number
  matrix?: number[]               // transform coefficients (per mode)
  offset?: number[]               // dest region offset (spatial)
  size?: number[]                 // dest region size (spatial)
  operator?: string | number      // combine sampled value into dest cell (Q)
  filter?: string[]               // per-axis filter (F): linear/nearest/mean/min/max/add
  edges?: string[]               // per-axis edge (E): loop/hold/mirror/zero
  meter?: WorkMeter               // the machine's work limit; past it the blit stops part way
}

export interface Transform {
  // Per source axis: a factor for each dest axis, then the translation.
  rows: number[][]
  // Per source axis: what the row's result is multiplied by to be pixels.
  scale: number[]
}

// Build the transform from the mode + flat M coefficients. `srcDims` (source
// spatial dims) turns `affine`, which speaks of 0..1 on both sides, into pixels,
// and gives `box` its omitted bounds: the full source extent.
export function buildTransform( mode: BlitMode, M: number[], rank: number, srcDims: number[] = [] ): Transform {
  const dims = Array.from( { length: rank }, ( _, a ) => srcDims[a] || 1 )
  const zero = () => dims.map( () => new Array( rank + 1 ).fill( 0 ) as number[] )

  if ( mode === "affine" ) {
    // M = rank rows x (rank+1) cols, row-major (linear part + translation).
    const rows = zero().map( ( row, r ) => row.map( ( _, c ) => M[ r * ( rank + 1 ) + c ] ?? ( r === c ? 1 : 0 ) ) )
    return { rows, scale: dims }
  }

  const rows = zero()
  const scale = dims.map( () => 1 )

  if ( mode === "map" ) {
    // M = [ srcAxis, min, max, srcAxis, min, max, ... ], positional by DEST axis:
    // triple k says destination axis k samples SOURCE axis srcAxis over [min,max]
    // (pixel coords). Re-pointing a dest axis at a different source axis SWAPS axes
    // -> transpose / rotation (a reversed range on a swapped axis = rotate). Dest
    // axes with no triple stay identity. Generalizes box (box == srcAxis at its own
    // position).
    const triples = Math.floor( M.length / 3 )
    for ( let i = 0; i < rank; i++ ) {
      const a = i < triples ? Math.floor( M[ 3 * i ] ) : -1
      if ( a >= 0 && a < rank ) {
        const lo = M[ 3 * i + 1 ]
        const hi = M[ 3 * i + 2 ]
        rows[a][i]    = hi - lo          // dest axis i drives source axis a
        rows[a][rank] = lo
      } else {
        rows[i][i] = dims[i]             // unspecified / invalid -> identity
      }
    }
    return { rows, scale }
  }

  // box: M = [ min_0, max_0, min_1, max_1, ... ] in source PIXEL coords, an
  // axis-aligned scale+translate. Omitted min/max default to [0, dim] (full
  // source), so a bare box is an identity copy, and so is an unknown mode.
  const box = mode === "box" ? M : []
  for ( let i = 0; i < rank; i++ ) {
    const lo = box[ 2 * i ] ?? 0
    const hi = box[ 2 * i + 1 ] ?? dims[i]
    rows[i][i]    = hi - lo
    rows[i][rank] = lo
  }
  return { rows, scale }
}

// The source position, in pixels, of a destination cell.
export function applyTransform( { rows, scale }: Transform, cell: number[], destDims: number[] ): number[] {
  return rows.map( ( row, r ) => {
    let v = row[cell.length] * scale[r]
    for ( let k = 0; k < cell.length; k++ ) v += row[k] * ( scale[r] * cell[k] ) / destDims[k]
    return v
  } )
}

// Footprint (in source texels, per spatial axis) covered by one destination
// texel: how far a step of one dest texel moves in the source, max over the dest
// axes. Drives minification reduction; <= 1 means no aliasing (point sample
// suffices).
function footprintOf( { rows, scale }: Transform, destDims: number[] ): number[] {
  return rows.map( ( row, r ) => {
    let fp = 0
    for ( let k = 0; k < destDims.length; k++ ) {
      const d = Math.abs( row[k] * scale[r] / destDims[k] )
      if ( d > fp ) fp = d
    }
    return fp
  } )
}

export function Blit( dest: Matrix, source: Matrix, options: BlitOptions = {} ): void {
  // A blit onto itself would read cells it has already written. The command
  // layer fails it, as it does a bad dimension; a direct caller gets nothing.
  if ( dest === source ) return
  const dimension = options.dimension ?? 0
  // Out-of-range channel dims are a no-op, not a crash: the command layer
  // fails the command; a direct caller gets nothing rather than a negative
  // rank and negative-length arrays.
  if ( !( dimension >= 0 && dimension <= dest.dim.length ) ) return
  // A buffer made with no size has no cells to copy.
  if ( !source.getSize() || !dest.getSize() ) return
  const mode = resolveMode( options.mode )
  const M = options.matrix ?? []
  const operator = options.operator ?? "set"
  const { filter, edges, meter } = options

  const rank = dest.dim.length - dimension
  const destSpatial = dest.dim.slice( dimension )
  // The source may have fewer axes than the destination; a missing one is 1.
  const srcSpatial = destSpatial.map( ( _, a ) => source.dim[ dimension + a ] ?? 1 )
  const transform = mode === "offset" ? undefined : buildTransform( mode, M, rank, srcSpatial )
  // The footprint drives magnify vs minify, and is the same for every cell.
  const footprint = transform ? footprintOf( transform, destSpatial ) : new Array( rank ).fill( 1 )

  const region = ClipBox( destSpatial, options.offset, options.size )
  if ( !region ) return
  const { offset, size } = region

  const channelPrefix = new Array( dimension ).fill( 0 )

  for ( const cell of DimIterate( size ) ) {
    // Destination spatial coordinate (region offset applied).
    const destCoord = cell.map( ( v, a ) => v + ( offset[a] || 0 ) )
    const src = transform
      ? applyTransform( transform, destCoord, destSpatial )
      : destCoord.map( ( v, a ) => v + ( M[a] ?? 0 ) )

    // Sample per-axis: the filter (F) op samples/combines (linear/nearest point, or
    // mean/min/max/add fold the footprint when minifying).
    const sampled = Sample( source, channelPrefix.concat( src ), {
      dimension, filter, edges, footprint, pixelCoordinates: true, meter
    } )
    if ( meter && !meter.spend() ) return

    const destPos = channelPrefix.concat( destCoord )
    for ( let ch = 0; ch < sampled.length; ch++ ) {
      if ( dimension > 0 ) destPos[0] = ch   // (single leading channel axis)
      const current = dest.read( destPos, 0 ) as number
      dest.write( OperatorApply( operator, current, sampled[ch] ), destPos )
    }
  }
}

export default Blit
