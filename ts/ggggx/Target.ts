import Matrix from "../ggg/Matrix"
import { GGG, } from "../ggg/Language"
import { MatrixEvents } from "./GXLanguage"
import { toInt, isString, isNumber } from "../common/util"
import { ggggxEncodingOptions } from "./GXLanguage"
import { GXContext } from "./GXContext"

export function TargetHookCommand( arg, target ) {
  const { code, state, value, machine } = arg
  const { create = false } = target

  state.create = false
  state.index = -1
  state.storage = undefined
  state.dim = []
  state.dimIndex = 0
  state.offset = []
  state.offsetIndex = 0
  // Reset the resolved target each command; command state persists across
  // invocations, so a write with no values must not reuse a prior buffer.
  state.buffer = null
  state.name = undefined
  // Without this, one read's E would set the encoding of every later one.
  state.encoding = undefined

  switch( code ) {
    case GGG.Register: {
      const buffer = machine.getRegisterNumbers( value ) as Matrix
      if ( buffer ) {
        machine.emit( MatrixEvents.Display, { buffer } )
      }
      break
    }
  }
}

export function TargetHookCode( arg ) {
  const { code, state, value, machine } = arg
  switch( code ) {
    case GGG.Size:
      state.dim = []
      state.dimIndex = 0
      break

    case GGG.Offset:
      state.offset = []
      state.offsetIndex = 0
      break
  }
}

export function TargetHookValue( arg ) {
  const { code, state, value, machine } = arg
  const { dim, offset } = state
  switch( code ) {
    case GGG.Size:
      if ( isNumber( value ) ) dim[state.dimIndex++] = toInt( value )
      break

    case GGG.Storage:
      state.storage = value
      break

    case GGG.Register:
      // The last one counts, as for every other command. NaN names nothing.
      if ( isString( value ) ) {
        state.name = value
        state.index = -1
      } else if ( isNumber( value ) ) {
        state.name = undefined
        state.index = Number.isNaN( value ) ? -1 : toInt( value )
      }
      break

    case GGG.Offset:
      if ( isNumber( value ) ) offset[state.offsetIndex++] = toInt( value )
      break

    case GGG.Encoding:
      state.encoding = ggggxEncodingOptions.get( value as string )
      break
  }
}

export function TargetResolveNumbers( arg ) {
  const { code, state, value, machine } = arg
  const { dim, offset, name, index, length, storage, create } = state

  const lookup = index >= 0 ? index : name
  // NamedList.get(undefined) intentionally means "the default/first item" for
  // API callers. Command syntax has no implicit target, however: only R selects
  // a matrix, while L is reserved for assigning a name on G30.
  const buffer:Matrix|null = lookup === undefined
    ? null
    : machine.getMatrix( lookup ) as Matrix

  if ( !buffer && create ) {
    // buffer = MatrixInit( lookup, { index, name, dim, storage } )
  }


  let encoding
  let size

  state.buffer = buffer
  state.offset = offset
  

  return { offset, buffer, dim, encoding, size }
}

function TargetBuffer( arg ) {
  const { machine, index, name } = arg
  const { state } = arg
  let { buffer } = state
  if ( buffer ) {
    return buffer
  }
  const context = GXContext( { machine } )
  const { MatrixResolve, MatrixInit } = context

  buffer = MatrixResolve( name ) || MatrixResolve( index )

  return buffer
}
