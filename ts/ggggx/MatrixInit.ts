import { GGG, GGGFail, Hooks, HookArgs } from "../ggg/Language"
import { isNumber, isString } from "../common/util"
import { GXFails } from "./GXLanguage"
import { StorageBytes, StorageTypes } from "./Storage"
import Matrix from "../ggg/Matrix"
import { TargetHookCode, TargetHookCommand, TargetHookValue } from "./Target"
import { DimAsked, DimSize } from "../ggg/Dim"
import { MatrixWrite } from "./MatrixWrite"



export function MatrixInitHookCommand( arg:HookArgs ) {
  const { state } = arg
  TargetHookCommand( arg, { create: true } )
  // Command state outlives the command: an L from an earlier G30 must not
  // rename whatever the next G30 addresses.
  state.newName = undefined
  // V and G: values written after the reshape, from the first cell.
  state.values = undefined
  state.repeat = false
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
  // V is held until the end so its place on the line, before or after G or S,
  // doesn't matter.
  if ( code === GGG.Value && isNumber( value ) ) {
    ( state.values = state.values || [] ).push( value )
  }
  if ( code === GGG.Repeat ) {
    state.repeat = !!value
  }
}

export function MatrixInitHookEnd( arg:HookArgs ) {
  const { machine, state } = arg
  const { index, name, newName, storage, values, repeat } = state || {}
  let { dim } = state || {}
  const registers = machine.getRegisterList( Matrix )

  // R selects (a name, or an index); only with no R does the name L assigns
  // find or create the buffer. A bare G30 makes a new unnamed buffer.
  const hasName = isString( name )
  const hasIndex = !hasName && isNumber( index ) && index >= 0
  const key = hasName ? name : hasIndex ? index : isString( newName ) ? newName : registers.list.length
  // L is a name and nothing else: L"0" makes a buffer called "0", where R"0"
  // may also mean the first one.
  let buffer = ( hasName || hasIndex ? machine.getMatrix( key ) : registers.named[key] ) as Matrix | undefined

  // With no S, a new buffer is as long as its V.
  if ( !buffer && values && !( dim && dim.length ) ) {
    dim = [ values.length ]
  }

  // T0 is a storage too: Array.
  if ( storage !== undefined && ( storage === "" || Number.isNaN( storage ) || !StorageTypes.get( storage ) ) ) {
    machine.outputFail( GGGFail.LimitExceeded, "unknown storage" )
    return
  }

  // The whole resulting shape counts: axes S leaves out keep their extent.
  const target = buffer
    ? buffer.resizeTarget( { dim, storage } )
    : { dim: DimAsked( dim ), storage: StorageTypes.get( storage || 0 ), same: false }
  const finalName = isString( newName ) ? newName : buffer ? buffer.name : isString( key ) ? key : ""
  const renames = !!buffer && buffer.name !== finalName
  if ( !target.same || renames ) {
    const bytes = target.same ? 0 : StorageBytes( target.storage )
    if ( !machine.checkMatrix( buffer, target.dim, bytes, finalName ) ) return
    if ( !target.same && !machine.work( DimSize( target.dim ) + ( buffer ? buffer.size : 0 ) ) ) return
  }

  if ( !buffer ) {
    // Registers are dense: a new buffer by index takes the next one.
    if ( hasIndex && index !== registers.list.length ) {
      machine.outputFail( GGGFail.BufferNotFound, GXFails.BufferNotFound )
      return
    }
    buffer = new Matrix( { name: isString( key ) ? key : "" } )
    registers.add( buffer )
    machine.madeMatrix( buffer )
  }

  if ( buffer.locked && !buffer.resizeTarget( { dim, storage } ).same ) {
    machine.outputFail( GGGFail.LimitExceeded, "buffer is locked" )
    return
  }

  const changes = !target.same || renames
  if ( changes ) machine.keepHostState( buffer )
  buffer.clear( { dim, storage } )

  // The same write as `G20 R<buffer> V...` (G1 to tile), after the reshape.
  if ( values ) {
    MatrixWrite( buffer, { data: values, fill: repeat, meter: machine.meter } )
  }

  if ( isString( newName ) && buffer.name !== newName ) {
    registers.setItemName( buffer, newName )
  }
  if ( changes ) machine.chargeMatrix( buffer )

  machine.outputOk()
}

export const MatrixInitHooks = {
  [Hooks.Command]: MatrixInitHookCommand,
  [Hooks.Code]: MatrixInitHookCode,
  [Hooks.Value]: MatrixInitHookValue,
  [Hooks.End]: MatrixInitHookEnd,
}

