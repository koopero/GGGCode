import { GGG, GGGFail, Hooks, HookArgs } from "../ggg/Language"
import { isNumber, toInt } from "../common/util"
import Matrix from "../ggg/Matrix"
import { MapTable, MapOptions, mapProblem } from "./Map"
import { EdgeList, FilterList } from "./Sample"
import { OperatorResolve } from "./Operators"
import NamedList from "../ggg/NamedList"

//
// MatrixMap (G42): look each source value up in a table register and write
// the result into the destination cell at the same coordinate. The work lives
// in ./Map.ts; this is the command-arg plumbing, laid out like MatrixConvolve
// (G41).
//
// Arg map:
//   R / L   -- source register   [index | name]; may be the destination
//   W       -- destination register (written; Q combines here)
//   M       -- table register: D channel axes (or none), then T lookup axes
//   T       -- lookup rank: how many lookup axes the table has [default 1],
//             so how many source values make one table position
//   V       -- domain lo,hi pairs, one per lookup axis (continue-last): lo
//             lands on the first table cell, hi on the last (default 0,N-1,
//             so a value is its own index)
//   F       -- filter per lookup axis (continue-last): 0 linear [default] /
//             1 nearest (floor); fold filters (mean/min/max/add) are refused
//   E       -- edge per lookup axis (continue-last) for positions off the
//             table: 0 loop / 1 hold [default] / 2 mirror / 3 zero
//   P / S   -- dest region offset / size (default whole dest spatial extent)
//   D       -- destination channel-dimension count (default 0)
//   Q       -- operator combining the looked-up value into the dest cell
//
// Fails with BufferNotFound for a missing register and BlitFailed when the map
// cannot run (destination is the table, T below 1, spatial shapes differ,
// channel counts or table rank don't fit, bad domain, fold filter, dimension out of range,
// unknown operator).
//

function reset( state: { [key: string]: any } ) {
  state.sourceRef = undefined
  state.destRef = undefined
  state.tableRef = undefined
  state.lookupRank = undefined
  state.domain = []
  state.filter = []
  state.edges = []
  state.mapOffset = []
  state.mapSize = []
  state.dimension = undefined
  state.operator = undefined
  state.operatorInvalid = false
}

function optName( value: number | string, list: NamedList<any> ): string {
  return isNumber( value )
    ? ( list.get( value )?.name ?? list.get( 0 )?.name ?? "" )
    : ( value as string )
}

function MatrixMapHookCommand( arg: HookArgs ) {
  reset( arg.state )
}

function MatrixMapHookValue( arg: HookArgs ) {
  const { code, state, value } = arg
  switch ( code ) {
    case GGG.Register:
      state.sourceRef = value
      break
    case GGG.Target:
      state.destRef = value
      break
    case GGG.Transform:   // M -- table register
      state.tableRef = value
      break
    case GGG.Storage:     // T -- lookup rank (a number; anything else is refused)
      state.lookupRank = isNumber( value ) ? toInt( value ) : NaN
      break
    case GGG.Value:       // V -- domain lo,hi pairs
      if ( isNumber( value ) ) state.domain.push( value )
      break
    case GGG.Failure:     // F -- filter (glyph reused, as in G40)
      state.filter.push( optName( value, FilterList ) )
      break
    case GGG.Encoding:    // E -- edge
      state.edges.push( optName( value, EdgeList ) )
      break
    case GGG.Offset:
      state.mapOffset.push( toInt( value ) )
      break
    case GGG.Size:
      state.mapSize.push( toInt( value ) )
      break
    case GGG.Dimension:
      if ( isNumber( value ) ) state.dimension = toInt( value )
      break
    case GGG.Operator:
      {
        const operator = OperatorResolve( value )
        state.operator = operator?.name
        state.operatorInvalid = !operator
      }
      break
  }
}

function MatrixMapHookEnd( arg: HookArgs ) {
  const { machine, state } = arg

  const source = machine.getMatrix( state.sourceRef ) as Matrix | undefined
  const dest = machine.getMatrix( state.destRef ) as Matrix | undefined
  const table = machine.getMatrix( state.tableRef ) as Matrix | undefined

  if ( !source || !dest || !table ) {
    machine.outputFail( GGGFail.BufferNotFound )
    return
  }

  const options: MapOptions = {
    dimension: state.dimension,
    lookupRank: state.lookupRank,
    domain: state.domain.length ? state.domain : undefined,
    filter: state.filter.length ? state.filter : undefined,
    edges: state.edges.length ? state.edges : undefined,
    offset: state.mapOffset.length ? state.mapOffset : undefined,
    size: state.mapSize.length ? state.mapSize : undefined,
    operator: state.operator,
    meter: machine.meter,
  }

  if ( state.operatorInvalid || mapProblem( dest, source, table, options ) ) {
    machine.outputFail( GGGFail.BlitFailed )
    return
  }

  MapTable( dest, source, table, options )
  machine.outputOk()
}

export const MatrixMapHooks = {
  [Hooks.Command]: MatrixMapHookCommand,
  [Hooks.Value]: MatrixMapHookValue,
  [Hooks.End]: MatrixMapHookEnd,
}
