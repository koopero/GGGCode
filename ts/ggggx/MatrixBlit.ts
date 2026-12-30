import { GGG, GGGFail, Hooks, HookArgs } from "../ggg/Language"
import { isNumber, toInt } from "../common/util"
import Matrix from "../ggg/Matrix"
import { Blit, BlitOptions } from "./Blit"
import { FilterList, EdgeList } from "./Sample"
import { OperatorResolve } from "./Operators"
import NamedList from "../ggg/NamedList"

//
// MatrixBlit (G40): copy from a SOURCE register into a DESTINATION register
// through a spatial transform, by inverse mapping. The heavy lifting lives in
// the Blit driver (./Blit.ts); this is just the command-arg plumbing.
//
// Arg map:
//   R / L   -- source register (sampled)   [index | name]
//   W       -- destination register (written; Q combines here)
//   M       -- transform coefficients, interpreted per the mode (box = source
//             min,max pairs in pixel coords; map = (srcAxis,min,max) triples,
//             one per dest axis, so axes can swap; affine = matrix; offset =
//             source lookup displacement per axis in pixel coords)
//   T       -- transform mode (box [default] / affine / map / offset; index | name)
//             ( T is the Storage glyph reused contextually -- G40 has no storage arg )
//   P / S   -- dest region offset / size (default whole dest spatial extent)
//   D       -- channel-dimension count (default 0 = all axes spatial)
//   Q       -- operator combining the sampled value into the dest cell (default set)
//   F       -- per-axis filter (list, continue-last): 0 linear / 1 nearest /
//             2 mean / 3 min / 4 max / 5 add. linear/nearest are point filters (no
//             footprint reduction -- a minifying linear lerps/aliases); mean/min/
//             max/add fold the footprint when minifying. (Failure glyph reused.)
//   E       -- per-axis edge (list, continue-last): 0 loop / 1 hold / 2 mirror /
//             3 zero. (Encoding glyph reused contextually -- G40 has no encoding.)
//
// Fails with BufferNotFound for a missing register and BlitFailed when the blit
// cannot run (destination is the source, unknown operator, dimension out of
// range).
//

function reset( state: { [key: string]: any } ) {
  state.sourceRef = undefined
  state.destRef = undefined
  state.matrix = []
  state.mode = undefined
  state.blitOffset = []
  state.blitSize = []
  state.dimension = undefined
  state.operator = undefined
  state.operatorInvalid = false
  state.filter = []    // F: per-axis filter names
  state.edges = []     // E: per-axis edge names
}

// Map an arg value (index or name) to an option name via the index-order list.
function optName( value: number | string, list: NamedList<any> ): string {
  return isNumber( value )
    ? ( list.get( value )?.name ?? list.get( 0 )?.name ?? "" )
    : ( value as string )
}

function MatrixBlitHookCommand( arg: HookArgs ) {
  reset( arg.state )
}

function MatrixBlitHookValue( arg: HookArgs ) {
  const { code, state, value } = arg
  switch ( code ) {
    case GGG.Register:
      state.sourceRef = value
      break
    case GGG.Target:
      state.destRef = value
      break
    case GGG.Transform:
      if ( isNumber( value ) ) state.matrix.push( value )
      break
    case GGG.Storage:
      state.mode = value
      break
    case GGG.Offset:
      state.blitOffset.push( toInt( value ) )
      break
    case GGG.Size:
      state.blitSize.push( toInt( value ) )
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
    case GGG.Failure:   // F -- per-axis filter (list)
      state.filter.push( optName( value, FilterList ) )
      break
    case GGG.Encoding:  // E -- per-axis edge (list)
      state.edges.push( optName( value, EdgeList ) )
      break
  }
}

function MatrixBlitHookEnd( arg: HookArgs ) {
  const { machine, state } = arg

  const source = machine.getMatrix( state.sourceRef ) as Matrix | undefined
  const dest = machine.getMatrix( state.destRef ) as Matrix | undefined

  if ( !source || !dest ) {
    machine.outputFail( GGGFail.BufferNotFound )
    return
  }

  // Cells are written as the source is sampled, so a blit onto itself would read
  // its own output. Refused whole, as in G41, even where the region read and the
  // region written are apart.
  if ( dest === source ) {
    machine.outputFail( GGGFail.BlitFailed )
    return
  }

  if ( state.operatorInvalid ) {
    machine.outputFail( GGGFail.BlitFailed )
    return
  }

  // D counts the leading channel axes, so it has to fit inside the dest's own
  // dim list: a negative count is not a count, and past the end there are no
  // spatial axes left to transform. Fail the command instead of running the
  // transform on a negative rank -- the driver sizes arrays from it.
  const dimension = state.dimension ?? 0
  if ( dimension < 0 || dimension > dest.dim.length ) {
    machine.outputFail( GGGFail.BlitFailed )
    return
  }

  const options: BlitOptions = {
    dimension: state.dimension,
    mode: state.mode,
    matrix: state.matrix,
    offset: state.blitOffset.length ? state.blitOffset : undefined,
    size: state.blitSize.length ? state.blitSize : undefined,
    operator: state.operator,
    meter: machine.meter,
    filter: state.filter.length ? state.filter : undefined,
    edges: state.edges.length ? state.edges : undefined,
  }

  Blit( dest, source, options )
  machine.outputOk()
}

export const MatrixBlitHooks = {
  [Hooks.Command]: MatrixBlitHookCommand,
  [Hooks.Value]: MatrixBlitHookValue,
  [Hooks.End]: MatrixBlitHookEnd,
}
