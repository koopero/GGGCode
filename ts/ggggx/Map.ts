import Matrix from "../ggg/Matrix"
import Sample, { EdgeList } from "./Sample"
import { OperatorApply } from "./Operators"
import { DimIterate } from "../ggg/Dim"
import { Edge, Filter } from "./GXLanguage"

//
// MatrixMap: look each SOURCE value up in a TABLE buffer and write the result
// into the DESTINATION cell at the same coordinate. Where Blit moves values
// between coordinates and Convolve combines neighbours, Map changes a value
// according to what it is: thresholds, curves, palettes, rule tables.
//
// The table's last axis is the lookup axis (N cells); any axes before it are
// channels. A value v reads table position x = (v - lo) / (hi - lo) * (N - 1),
// so lo lands on the first cell and hi on the last (hi < lo runs backwards).
// With no domain a value is its own index (lo 0, hi N-1). The position is read
// with the shared sampler in pixel coordinates: linear interpolates between
// cells, nearest takes the cell at or below x, and the edge rules handle
// positions off the table -- hold (clamp) by default, since values clamp
// naturally where coordinates tile.
//
// Channels. The destination has C channels (the product of its first D dims)
// and a spatial shape (the rest). The source must end in that same spatial
// shape; its axes before it are S source channels. The table is rank 1 (shared
// by every channel) or rank D+1 with its first D dims equal to the
// destination's (one row per channel). S == 1 indexes every channel with the
// one value (palette expansion with a channel table); S == C has channel c look
// up source channel c.
//
// Each destination cell's source channels are read before any of its channels
// is written, so the source may be the destination.
//

export interface MapOptions {
  dimension?: number          // leading channel-dim count of the destination (default 0)
  domain?: number[]           // lo,hi pairs, one per lookup axis (one axis for now)
  filter?: string             // linear (default) / nearest
  edge?: string               // loop / hold (default) / mirror / zero
  offset?: number[]           // dest region offset (spatial)
  size?: number[]             // dest region size (spatial)
  operator?: string | number  // combine the looked-up value into the dest cell (Q)
}

interface MapShape {
  channels: number       // C: destination channel count
  spatial: number[]      // destination spatial dims
  sourceChannels: number // S
  tableChannels: boolean // the table has one row per destination channel
  entries: number        // N: lookup-axis size
}

function product( dims: number[] ): number {
  let n = 1
  for ( const d of dims ) n *= Math.max( 1, d )
  return n
}

function shapeOf( dest: Matrix, source: Matrix, table: Matrix, dimension: number ): MapShape | string {
  if ( dimension < 0 || dimension > dest.dim.length ) return "dimension out of range"
  const spatial = dest.dim.slice( dimension )
  const channels = product( dest.dim.slice( 0, dimension ) )

  const lead = source.dim.length - spatial.length
  if ( lead < 0 ) return "source is smaller than the destination's spatial shape"
  for ( let a = 0; a < spatial.length; a++ )
    if ( source.dim[ lead + a ] !== spatial[a] ) return "source and destination spatial shapes differ"
  const sourceChannels = product( source.dim.slice( 0, lead ) )
  if ( sourceChannels !== 1 && sourceChannels !== channels ) return "source channels fit neither 1 nor the destination's"

  let tableChannels: boolean
  if ( table.dim.length === 1 ) tableChannels = false
  else if ( table.dim.length === dimension + 1 ) {
    for ( let d = 0; d < dimension; d++ )
      if ( table.dim[d] !== dest.dim[d] ) return "table channel dims differ from the destination's"
    tableChannels = true
  } else return "table rank is neither 1 nor D+1"

  return { channels, spatial, sourceChannels, tableChannels, entries: Math.max( 1, table.dim[ table.dim.length - 1 ] ) }
}

// Why a map cannot run, or undefined when it can. Checked before any write so a
// refused command leaves the destination untouched.
export function mapProblem( dest: Matrix, source: Matrix, table: Matrix, options: MapOptions = {} ): string | undefined {
  if ( dest === table ) return "destination is the table"
  const shape = shapeOf( dest, source, table, options.dimension ?? 0 )
  if ( typeof shape === "string" ) return shape
  const filter = options.filter ?? Filter.Linear
  if ( filter !== Filter.Linear && filter !== Filter.Nearest ) return "filter is not a point filter"
  if ( options.edge !== undefined && !EdgeList.get( options.edge ) ) return "unknown edge"
  const domain = options.domain
  if ( domain && domain.length ) {
    if ( domain.length !== 2 ) return "domain takes one lo,hi pair"
    if ( domain[0] === domain[1] && shape.entries > 1 ) return "domain is empty"
  }
  return undefined
}

export function MapTable( dest: Matrix, source: Matrix, table: Matrix, options: MapOptions = {} ): void {
  const dimension = options.dimension ?? 0
  const shape = shapeOf( dest, source, table, dimension )
  if ( typeof shape === "string" ) return   // mapProblem refuses these first
  const { channels, spatial, sourceChannels, tableChannels, entries } = shape
  const operator = options.operator ?? "set"
  const sampleOptions = {
    dimension: tableChannels ? dimension : 0,
    filter: [ options.filter === Filter.Nearest ? Filter.Nearest : Filter.Linear ],
    edges: [ options.edge ?? Edge.Hold ],
    pixelCoordinates: true,
  }

  const domain = options.domain && options.domain.length === 2 ? options.domain : undefined
  const position = ( v: number ): number => {
    if ( !domain ) return v
    const [ lo, hi ] = domain
    return lo === hi ? 0 : ( v - lo ) / ( hi - lo ) * ( entries - 1 )
  }
  const tablePrefix = new Array( tableChannels ? dimension : 0 ).fill( 0 )
  const lookup = ( v: number ): number[] => Sample( table, tablePrefix.concat( [ position( v ) ] ), sampleOptions )

  // Region: P/S over the destination's spatial axes, clipped to it.
  const offset = spatial.map( ( _, a ) => Math.max( 0, options.offset?.[a] ?? 0 ) )
  const size = spatial.map( ( d, a ) => {
    const s = options.size && options.size.length ? ( options.size[a] ?? d ) : d
    return Math.max( 0, Math.min( s, d - offset[a] ) )
  } )
  if ( size.some( s => s === 0 ) ) return

  const destPrefix = new Array( dimension ).fill( 0 )
  const sourcePrefix = new Array( source.dim.length - spatial.length ).fill( 0 )

  for ( const cell of DimIterate( size ) ) {
    const coord = cell.map( ( v, a ) => v + offset[a] )
    const inputs = source.read( sourcePrefix.concat( coord ), new Array( sourceChannels ).fill( 0 ) ) as number[]

    const result = new Array( channels )
    if ( sourceChannels === 1 ) {
      const row = lookup( inputs[0] )
      for ( let c = 0; c < channels; c++ ) result[c] = tableChannels ? row[c] : row[0]
    } else {
      for ( let c = 0; c < channels; c++ ) {
        const row = lookup( inputs[c] )
        result[c] = tableChannels ? row[c] : row[0]
      }
    }

    const destPos = destPrefix.concat( coord )
    const current = dest.read( destPos, new Array( channels ).fill( 0 ) ) as number[]
    for ( let c = 0; c < channels; c++ ) result[c] = OperatorApply( operator, current[c], result[c] )
    dest.write( result, destPos )
  }
}

export default MapTable
