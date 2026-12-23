import { GGG, GGGFail, Hooks, HookArgs } from "../ggg/Language"
import { isNumber, toInt } from "../common/util"
import Matrix from "../ggg/Matrix"
import { Convolve, ConvolveOptions, convolveProblem } from "./Convolve"
import { EdgeList } from "./Sample"
import { OperatorResolve } from "./Operators"
import NamedList from "../ggg/NamedList"

//
// MatrixConvolve (G41): slide a kernel register over a source register and
// write one reduced value per destination cell. The work lives in ./Convolve.ts;
// this is the command-arg plumbing, laid out like MatrixBlit (G40).
//
// Arg map:
//   R / L   -- source register (sampled)   [index | name]
//   W       -- destination register (written; Q combines here)
//   M       -- kernel register; its dims are the kernel size per spatial axis
//   T       -- mode: add [default] / normalized / min / max (index | name)
//   V       -- kernel anchor per axis: the kernel cell over each destination
//             cell (default floor(size/2); may lie outside the kernel)
//   P / S   -- dest region offset / size (default whole dest spatial extent)
//   D       -- channel-dimension count (default 0 = all axes spatial)
//   Q       -- operator combining the result into the dest cell (default set)
//   E       -- per-axis edge (list, continue-last): 0 loop / 1 hold / 2 mirror /
//             3 zero, where zero means a tap outside the source takes no part
//
// Fails with BufferNotFound for a missing register and BlitFailed when the
// convolve cannot run (destination is the source or kernel, unknown mode or
// operator, dimension out of range, kernel rank too high, normalized kernel
// summing to 0).
//

function reset( state: { [key: string]: any } ) {
  state.sourceRef = undefined
  state.destRef = undefined
  state.kernelRef = undefined
  state.mode = undefined
  state.anchor = []
  state.convolveOffset = []
  state.convolveSize = []
  state.dimension = undefined
  state.operator = undefined
  state.operatorInvalid = false
  state.edges = []
}

// Where an infinite anchor is held, as in C++.
const FarAnchor = 0x3fffffff

function edgeName( value: number | string, list: NamedList<any> ): string {
  return isNumber( value )
    ? ( list.get( value )?.name ?? list.get( 0 )?.name ?? "" )
    : ( value as string )
}

function MatrixConvolveHookCommand( arg: HookArgs ) {
  reset( arg.state )
}

function MatrixConvolveHookValue( arg: HookArgs ) {
  const { code, state, value } = arg
  switch ( code ) {
    case GGG.Register:
      state.sourceRef = value
      break
    case GGG.Target:
      state.destRef = value
      break
    case GGG.Transform:   // M -- kernel register
      state.kernelRef = value
      break
    case GGG.Storage:     // T -- mode
      state.mode = value
      break
    case GGG.Value:       // V -- kernel anchor
      if ( isNumber( value ) ) state.anchor.push( Math.max( -FarAnchor, Math.min( FarAnchor, toInt( value ) ) ) )
      break
    case GGG.Offset:
      state.convolveOffset.push( toInt( value ) )
      break
    case GGG.Size:
      state.convolveSize.push( toInt( value ) )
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
    case GGG.Encoding:    // E -- per-axis edge (list)
      state.edges.push( edgeName( value, EdgeList ) )
      break
  }
}

function MatrixConvolveHookEnd( arg: HookArgs ) {
  const { machine, state } = arg

  const source = machine.getMatrix( state.sourceRef ) as Matrix | undefined
  const dest = machine.getMatrix( state.destRef ) as Matrix | undefined
  const kernel = machine.getMatrix( state.kernelRef ) as Matrix | undefined

  if ( !source || !dest || !kernel ) {
    machine.outputFail( GGGFail.BufferNotFound )
    return
  }

  const options: ConvolveOptions = {
    dimension: state.dimension,
    mode: state.mode,
    anchor: state.anchor.length ? state.anchor : undefined,
    offset: state.convolveOffset.length ? state.convolveOffset : undefined,
    size: state.convolveSize.length ? state.convolveSize : undefined,
    operator: state.operator,
    meter: machine.meter,
    edges: state.edges.length ? state.edges : undefined,
  }

  if ( state.operatorInvalid || convolveProblem( dest, source, kernel, options ) ) {
    machine.outputFail( GGGFail.BlitFailed )
    return
  }

  Convolve( dest, source, kernel, options )
  machine.outputOk()
}

export const MatrixConvolveHooks = {
  [Hooks.Command]: MatrixConvolveHookCommand,
  [Hooks.Value]: MatrixConvolveHookValue,
  [Hooks.End]: MatrixConvolveHookEnd,
}
