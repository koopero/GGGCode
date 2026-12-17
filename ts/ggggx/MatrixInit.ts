import { GGG, GGGFail, Hooks, HookArgs } from "../ggg/Language"
import { isNumber, isString } from "../common/util"
import { GXFails } from "./GXLanguage"
import { StorageTypes } from "./Storage"
import Matrix from "../ggg/Matrix"
import { TargetHookCode, TargetHookCommand, TargetHookValue } from "./Target"
import { DimFrom, DimSize } from "../ggg/Dim"



export function MatrixInitHookCommand( arg:HookArgs ) {
  const { state } = arg
  TargetHookCommand( arg, { create: true } )
  // Command state outlives the command: an L from an earlier G30 must not
  // rename whatever the next G30 addresses.
  state.newName = undefined
}

export function MatrixInitHookCode( arg:HookArgs ) {
  const { code, state } = arg
  TargetHookCode( arg )
}

export function MatrixInitHookValue( arg:HookArgs ) {
  TargetHookValue( arg )

  const { code, state, value } = arg
  // L assigns a name; it never selects. Held separately from the R selector
  // (state.name / state.index) so `G30 R"img" L"icon"` renames one buffer rather
  // than addressing two.
  if ( code === GGG.Alias && isString( value ) ) {
    state.newName = value
  }
}

export function MatrixInitHookEnd( arg:HookArgs ) {
  const { machine, state } = arg
  const { index, name, newName, dim, storage } = state || {}
  const registers = machine.getRegisterList( Matrix )

  // R selects (a name, or an index); only with no R does the name L assigns
  // find or create the buffer. A bare G30 makes a new unnamed buffer.
  const hasName = isString( name )
  const hasIndex = !hasName && isNumber( index ) && index >= 0
  const key = hasName ? name : hasIndex ? index : isString( newName ) ? newName : registers.list.length
  let buffer = machine.getMatrix( key )

  if ( storage && !StorageTypes.get( storage ) ) {
    machine.outputFail( GGGFail.LimitExceeded, "unknown storage" )
    return
  }

  if ( !machine.checkRegister( DimSize( DimFrom( dim ) ), !buffer ) ) return

  if ( !buffer ) {
    // Registers are dense: a new buffer by index takes the next one.
    if ( hasIndex && index !== registers.list.length ) {
      machine.outputFail( GGGFail.BufferNotFound, GXFails.BufferNotFound )
      return
    }
    buffer = new Matrix( { name: isString( key ) ? key : "" } )
    machine.getRegister( Matrix, key, buffer )
  }

  if ( buffer.locked && !buffer.resizeTarget( { dim, storage } ).same ) {
    machine.outputFail( GGGFail.LimitExceeded, "buffer is locked" )
    return
  }

  buffer.clear( { dim, storage } )

  if ( isString( newName ) && buffer.name !== newName ) {
    registers.setItemName( buffer, newName )
  }

  machine.outputOk()
}

export const MatrixInitHooks = {
  [Hooks.Command]: MatrixInitHookCommand,
  [Hooks.Code]: MatrixInitHookCode,
  [Hooks.Value]: MatrixInitHookValue,
  [Hooks.End]: MatrixInitHookEnd,
}

