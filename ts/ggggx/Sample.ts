type FloatT = number
type IntT = number

import { floor, ceil, mod, max, min, toVector } from "../common/math"
import Matrix from "../ggg/Matrix"
import type { WorkMeter } from "../ggg/Work"
import { VecArg } from "../ggg/Language"
import { Filter, Edge } from "./GXLanguage"
import NamedList from "../ggg/NamedList"
import { EnumValue } from "../ggg/EnumRepository"


interface ResolvedAxis {
  index0: IntT
  index1: IntT
  fraction: FloatT
}

// Per-axis filter -- the `F` arg vocabulary (index order is the contract, mirrored
// in C++). One op per axis chooses how to sample / combine:
//   linear  -- lerp the two neighbouring texels (no footprint reduction, so a
//              minifying linear just lerps the centre and aliases).
//   nearest -- the single nearest texel (point).
//   mean    -- box-average the footprint when minifying (anti-aliases); explicit,
//              not what linear does implicitly.
//   min/max/add -- pool the footprint (extrema / sum).
// linear & nearest are point filters (no fold); mean/min/max/add fold the footprint
// when minifying and degrade to a point sample when magnifying.
export const FilterList = new NamedList<EnumValue>( [
  { index: 0, name: Filter.Linear, description: "Linear interpolation." },
  { index: 1, name: Filter.Nearest, description: "Nearest-neighbour sampling." },
  { index: 2, name: "mean", description: "Mean footprint reduction." },
  { index: 3, name: "min", description: "Minimum footprint reduction." },
  { index: 4, name: "max", description: "Maximum footprint reduction." },
  { index: 5, name: "add", description: "Sum footprint reduction." },
] )

// Edge order for the `E` arg. Index 0 = loop (wrap) -- the default; internal
// string is still Edge.Repeat.
export const EdgeList = new NamedList<EnumValue>( [
  { index: 0, name: Edge.Repeat, description: "Wrap at the edge." },
  { index: 1, name: Edge.Hold, description: "Clamp to the edge value." },
  { index: 2, name: Edge.Mirror, description: "Mirror across the edge." },
  { index: 3, name: Edge.Zero, description: "Read zero outside the buffer." },
] )

// Cap on taps per spatial axis, so a huge footprint stays deterministic + bounded.
const MAX_TAPS = 8
// Rounding noise to forgive, in texels: in a position, and in a footprint before
// it costs another tap.
const EPS = 1e-6

function isFold( op: string ): boolean {
  return op === "mean" || op === "min" || op === "max" || op === "add"
}

export interface SampleOptions {
  dimension?: IntT
  filter?: string[]     // per spatial axis (continue-last); default linear
  edges?: string[]      // per spatial axis (continue-last); default loop (=repeat)
  footprint?: number[]  // per spatial axis, source-texel extent; default 0 (point)
  pixelCoordinates?: boolean // internal: spatial positions are pixels, not normalized
  meter?: WorkMeter     // the machine's work limit, when one is running this
}

// Continue-last pick from a per-axis list (a single value broadcasts to all axes).
export function pick( list: string[] | undefined, a: IntT, dflt: string ): string {
  if ( !list || !list.length ) return dflt
  return list[ min( a, list.length - 1 ) ]
}

//
// N-D separable sampler: at each spatial axis, sample/combine per that axis's
// `filter` op -- linear (lerp the two neighbours) or nearest (point) are point
// filters with no footprint reduction (so a minifying linear just lerps the centre
// and aliases); mean/min/max/add reduce the footprint when MINIFYING by
// point-sampling its taps and folding them (and degrade to a point when
// magnifying). Edge handling is per axis. Coordinates are normalized unless the
// internal pixel-coordinate path is selected. The leading `dimension` axes are
// channels, read as one contiguous block. The sampling primitive under
// MatrixBlit (G40).
//
export default function Sample( buffer:Matrix, position:VecArg = 0, options:SampleOptions = {} ):number[] {
  const { dim } = buffer
  const { dimension = 0, filter, edges, footprint, pixelCoordinates = false, meter } = options
  const pos = toVector( position ).slice()

  let channels = 1
  for ( let d = 0; d < dimension; d++ ) channels *= dim[d] ?? 1
  if ( channels < 1 ) channels = 1

  function read():number[] {
    // Once the work is up every tap reads as 0; the caller drops the result.
    if ( meter && !meter.spend( channels ) ) return new Array( channels ).fill( 0 )
    // Edge.Zero resolves an out-of-range spatial axis to -1. Matrix's flat
    // offset intentionally permits axis-0 offsets for contiguous access, so
    // consume the sampler sentinel here before it can alias the previous row.
    for ( let d = dimension; d < pos.length; d++ )
      if ( pos[d] < 0 ) return new Array( channels ).fill( 0 )
    return buffer.read( pos, new Array( channels ) ) as number[]
  }

  // Each axis points `pos` at the texels it combines, then puts its own
  // coordinate back: the next tap of an outer axis re-enters this axis and
  // must see the original (fractional) centre, not the last texel index.
  function combineAxis( dimIndex:IntT ):number[] {
    const saved = pos[dimIndex]
    const out = combineAxisAt( dimIndex )
    pos[dimIndex] = saved
    return out
  }

  function combineAxisAt( dimIndex:IntT ):number[] {
    const a = dimIndex - dimension
    const op = pick( filter, a, Filter.Linear )
    const edge = pick( edges, a, Edge.Repeat )
    const fp = footprint ? ( footprint[a] || 0 ) : 0
    const size = max( 1, dim[dimIndex] ?? 1 )
    const center = pos[dimIndex] || 0

    const inner = ():number[] => dimIndex > dimension ? combineAxis( dimIndex - 1 ) : read()

    // MINIFY fold (mean/min/max/add): point-sample the footprint's taps and reduce.
    if ( isFold( op ) && fp > 1 + EPS ) {
      const taps = max( 1, min( MAX_TAPS, ceil( fp - EPS ) ) )
      const fpStep = pixelCoordinates ? fp : fp / size
      const init = op === "min" ? Infinity : op === "max" ? -Infinity : 0
      const acc = new Array( channels ).fill( init )
      for ( let t = 0; t < taps && !meter?.over; t++ ) {
        // The middle of slice t, from the centre. Multiplied before it is
        // divided, so that a whole texel comes out as one.
        const offset = fpStep * ( 2 * t + 1 - taps ) / ( 2 * taps )
        pos[dimIndex] = resolveAxis(
          center + offset, size, Filter.Nearest, edge, pixelCoordinates
        ).index0
        const s = inner()
        for ( let i = 0; i < channels; i++ ) {
          if ( op === "min" ) acc[i] = min( acc[i], s[i] )
          else if ( op === "max" ) acc[i] = max( acc[i], s[i] )
          else acc[i] += s[i]
        }
      }
      if ( op === "mean" ) for ( let i = 0; i < channels; i++ ) acc[i] /= taps
      return acc
    }

    // linear lerps; nearest (and a fold op when magnifying) point-samples the centre.
    if ( op !== Filter.Linear ) {
      pos[dimIndex] = resolveAxis(
        center, size, Filter.Nearest, edge, pixelCoordinates
      ).index0
      return inner()
    }
    const { index0, index1, fraction } = resolveAxis(
      center, size, Filter.Linear, edge, pixelCoordinates
    )
    pos[dimIndex] = index0
    const sampA = inner()
    if ( fraction === 0 || index0 === index1 ) return sampA
    pos[dimIndex] = index1
    const sampB = inner()
    for ( let i = 0; i < channels; i++ ) sampA[i] = sampA[i] * ( 1 - fraction ) + sampB[i] * fraction
    return sampA
  }

  if ( pos.length === 0 ) return read()
  return combineAxis( pos.length - 1 )
}


const FAR = 2 ** 30

// The texel an edge mode reads for an index that may be outside. -1 reads zero.
function edgeIndex( index: IntT, size: IntT, edge: string ): IntT {
  switch ( edge ) {
    case Edge.Zero:
      return index < 0 || index >= size ? -1 : index
    case Edge.Hold:
      return max( 0, min( size - 1, index ) )
    case Edge.Mirror: {
      const within = mod( index, size )
      return floor( index / size ) % 2 === 0 ? within : size - 1 - within
    }
    default: // Edge.Repeat (loop)
      return mod( index, size )
  }
}

// Resolve a normalized (default) or pixel-space axis position to texel index(es).
// `filter` only chooses 1 vs 2 taps; `edge` clamps/wraps out-of-range. A position
// that rounding left just below a whole texel (4/3 - 1/3) counts as that texel.
function resolveAxis(
  val: FloatT, size: IntT, filter: string, edge: string,
  pixelCoordinates:boolean = false
): ResolvedAxis {
  size = max( 1, size )
  if ( !pixelCoordinates ) val *= size
  // Infinity is a place far off the edge, and NaN the start, as in C++.
  val = max( -FAR, min( FAR, val || 0 ) )
  const whole = floor( val + EPS )
  const index0 = edgeIndex( whole, size, edge )
  if ( filter === Filter.Nearest ) return { index0, index1: index0, fraction: 0 }
  const fraction = val - whole
  return { index0, index1: edgeIndex( whole + 1, size, edge ), fraction: fraction <= EPS ? 0 : fraction }
}
