import type { WorkMeter } from "../ggg/Work"
import Matrix from "../ggg/Matrix"
import Sample from "./Sample"
import { OperatorApply } from "./Operators"
import { DimIterate } from "../ggg/Dim"
import { ClipBox } from "./Regions"
import { Edge, Filter } from "./GXLanguage"

//
// MatrixMap: look each SOURCE value up in a TABLE buffer and write the result
// into the DESTINATION cell at the same coordinate. Where Blit moves values
// between coordinates and Convolve combines neighbours, Map changes a value
// according to what it is: thresholds, curves, palettes, rule tables.
//
// The table ends in K lookup axes (K = the lookupRank option, T; default 1);
// any axes before them are channels. K source values make one table position:
// on lookup axis k a value v reads x = (v - lo) / (hi - lo) * (N - 1), so lo
// lands on the first cell and hi on the last (hi < lo runs backwards). The
// domain is one lo,hi pair per axis, the last pair continuing; with none a
// value is its own index (lo 0, hi N-1). The position is read with the shared
// sampler in pixel coordinates, so the filter and edge lists are per lookup
// axis: linear interpolates (bilinear, trilinear ...), nearest takes the cell at
// or below, and positions off the table hold (clamp) by default, since values
// clamp naturally where coordinates tile.
//
// Channels. The destination has C channels (the product of its first D dims)
// and a spatial shape (the rest). The source must end in that same spatial
// shape; its axes before it are S source channels. The table is rank K (shared
// by every channel) or rank D+K with its first D dims equal to the
// destination's (one table per channel). S == K makes one position for every
// channel (palette expansion with a channel table); S == C*K gives channel c
// its own position, from source channels c*K .. c*K+K-1. Source value k
// indexes lookup axis k.
//
// Each destination cell's source channels are read before any of its channels
// is written, so the source may be the destination.
//

export interface MapOptions {
  dimension?: number          // leading channel-dim count of the destination (default 0)
  lookupRank?: number         // K: lookup axes in the table (default 1)
  domain?: number[]           // lo,hi pairs, one per lookup axis (continue-last)
  filter?: string[]           // per lookup axis (continue-last): linear (default) / nearest
  edges?: string[]            // per lookup axis (continue-last): loop / hold (default) / mirror / zero
  offset?: number[]           // dest region offset (spatial)
  size?: number[]             // dest region size (spatial)
  operator?: string | number  // combine the looked-up value into the dest cell (Q)
  meter?: WorkMeter   // the machine's work limit; past it the command stops part way
}

interface MapShape {
  channels: number       // C: destination channel count
  spatial: number[]      // destination spatial dims
  lookupRank: number     // K
  sourceChannels: number // S: K or C*K
  tableChannels: boolean // the table has one block per destination channel
  entries: number[]      // N per lookup axis
}

function product( dims: number[] ): number {
  let n = 1
  for ( const d of dims ) n *= Math.max( 1, d )
  return n
}

function shapeOf( dest: Matrix, source: Matrix, table: Matrix, dimension: number, lookupRank: number ): MapShape | string {
  if ( !Number.isInteger( lookupRank ) || lookupRank < 1 ) return "lookup rank is below 1"
  if ( !( dimension >= 0 && dimension <= dest.dim.length ) ) return "dimension out of range"
  const spatial = dest.dim.slice( dimension )
  const channels = product( dest.dim.slice( 0, dimension ) )

  const lead = source.dim.length - spatial.length
  if ( lead < 0 ) return "source is smaller than the destination's spatial shape"
  for ( let a = 0; a < spatial.length; a++ )
    if ( source.dim[ lead + a ] !== spatial[a] ) return "source and destination spatial shapes differ"
  const sourceChannels = product( source.dim.slice( 0, lead ) )
  if ( sourceChannels !== lookupRank && sourceChannels !== channels * lookupRank )
    return "source channels fit neither K nor C*K"

  let tableChannels: boolean
  if ( table.dim.length === lookupRank ) tableChannels = false
  else if ( table.dim.length === dimension + lookupRank ) {
    for ( let d = 0; d < dimension; d++ )
      if ( table.dim[d] !== dest.dim[d] ) return "table channel dims differ from the destination's"
    tableChannels = true
  } else return "table rank is neither K nor D+K"

  const entries = table.dim.slice( table.dim.length - lookupRank ).map( n => Math.max( 1, n ) )
  return { channels, spatial, lookupRank, sourceChannels, tableChannels, entries }
}

// Why a map cannot run, or undefined when it can. Checked before any write so a
// refused command leaves the destination untouched.
export function mapProblem( dest: Matrix, source: Matrix, table: Matrix, options: MapOptions = {} ): string | undefined {
  if ( dest === table ) return "destination is the table"
  if ( dest.isText || source.isText || table.isText ) return "a buffer holds text"
  const shape = shapeOf( dest, source, table, options.dimension ?? 0, options.lookupRank ?? 1 )
  if ( typeof shape === "string" ) return shape
  for ( const filter of options.filter ?? [] )
    if ( filter !== Filter.Linear && filter !== Filter.Nearest ) return "filter is not a point filter"
  const domain = options.domain
  if ( domain && domain.length ) {
    if ( domain.length % 2 ) return "domain takes whole lo,hi pairs"
    const pairs = domain.length / 2
    if ( pairs > shape.lookupRank ) return "domain has more pairs than lookup axes"
    for ( let k = 0; k < shape.lookupRank; k++ ) {
      const p = Math.min( k, pairs - 1 )
      if ( domain[ 2 * p ] === domain[ 2 * p + 1 ] && shape.entries[k] > 1 ) return "domain is empty"
    }
  }
  return undefined
}

export function MapTable( dest: Matrix, source: Matrix, table: Matrix, options: MapOptions = {} ): void {
  const dimension = options.dimension ?? 0
  const shape = shapeOf( dest, source, table, dimension, options.lookupRank ?? 1 )
  if ( typeof shape === "string" ) return   // mapProblem refuses these first
  const { channels, spatial, lookupRank: K, sourceChannels, tableChannels, entries } = shape
  const operator = options.operator ?? "set"
  const sampleOptions = {
    dimension: tableChannels ? dimension : 0,
    filter: options.filter && options.filter.length ? options.filter : [ Filter.Linear ],
    edges: options.edges && options.edges.length ? options.edges : [ Edge.Hold ],
    pixelCoordinates: true,
    meter: options.meter,
  }
  const { meter } = options

  const domain = options.domain && options.domain.length >= 2 ? options.domain : undefined
  const pairs = domain ? domain.length / 2 : 0
  const position = ( v: number, k: number ): number => {
    if ( !domain ) return v
    const p = Math.min( k, pairs - 1 )
    const lo = domain[ 2 * p ], hi = domain[ 2 * p + 1 ]
    return lo === hi ? 0 : ( v - lo ) / ( hi - lo ) * ( entries[k] - 1 )
  }
  const tablePrefix = new Array( tableChannels ? dimension : 0 ).fill( 0 )
  // The table values at the position made of values[from .. from+K-1].
  const lookup = ( values: number[], from: number ): number[] => {
    const pos = tablePrefix.slice()
    for ( let k = 0; k < K; k++ ) pos.push( position( values[ from + k ], k ) )
    return Sample( table, pos, sampleOptions )
  }

  // Region: P/S over the destination's spatial axes, clipped to it.
  const region = ClipBox( spatial, options.offset, options.size )
  if ( !region ) return
  const { offset, size } = region

  const destPrefix = new Array( dimension ).fill( 0 )
  const sourcePrefix = new Array( source.dim.length - spatial.length ).fill( 0 )

  for ( const cell of DimIterate( size ) ) {
    if ( meter && !meter.spend( sourceChannels + channels ) ) return
    const coord = cell.map( ( v, a ) => v + offset[a] )
    const inputs = source.read( sourcePrefix.concat( coord ), new Array( sourceChannels ).fill( 0 ) ) as number[]

    const result = new Array( channels )
    if ( sourceChannels === K ) {
      const row = lookup( inputs, 0 )
      for ( let c = 0; c < channels; c++ ) result[c] = tableChannels ? row[c] : row[0]
    } else {
      for ( let c = 0; c < channels; c++ ) {
        const row = lookup( inputs, c * K )
        result[c] = tableChannels ? row[c] : row[0]
      }
    }

    if ( meter?.over ) return
    const destPos = destPrefix.concat( coord )
    const current = dest.read( destPos, new Array( channels ).fill( 0 ) ) as number[]
    for ( let c = 0; c < channels; c++ ) result[c] = OperatorApply( operator, current[c], result[c] )
    dest.write( result, destPos )
  }
}

export default MapTable
