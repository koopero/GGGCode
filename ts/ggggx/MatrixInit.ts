import { GGG, GGGFail, Hooks, HookArgs } from "../ggg/Language"
import { isNumber, isString, utf8Length } from "../common/util"
import { GXFails } from "./GXLanguage"
import { StorageBytes, StorageGet } from "./Storage"
import Matrix, { TextFails } from "../ggg/Matrix"
import { TargetHookCode, TargetHookCommand, TargetHookValue } from "./Target"
import { DimAsked, DimSize } from "../ggg/Dim"
import { MemoryPool } from "../ggg/Memory"
import { MatrixWrite, MatrixWriteText } from "./MatrixWrite"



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
  // V is held until the end so its place on the line, before or after G, S or T,
  // doesn't matter.
  if ( code === GGG.Value ) {
    ( state.values = state.values || [] ).push( value )
  }
  if ( code === GGG.Repeat ) {
    state.repeat = !!value
  }
}

export function MatrixInitHookEnd( arg:HookArgs ) {
  const { machine, state } = arg
  const { index, name, newName, storage, repeat } = state || {}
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

  // T0 is a storage too: Array.
  const asked = storage === undefined || storage === "" || Number.isNaN( storage ) ? undefined : StorageGet( storage )
  if ( storage !== undefined && !asked ) {
    machine.outputFail( GGGFail.LimitExceeded, "unknown storage" )
    return
  }
  const kind = asked || buffer?.storage || StorageGet( 0 )!

  // A buffer of numbers takes the numbers in V; text among them is passed over.
  let values:( number|string )[]|undefined = kind.text ? state.values : state.values?.filter( isNumber )
  if ( !values?.length ) values = undefined

  // With no S, a new buffer is as long as its V.
  if ( !buffer && values && !( dim && dim.length ) ) {
    dim = [ values.length ]
  }

  if ( buffer && !!kind.text !== buffer.isText ) {
    machine.outputFail( GGGFail.LimitExceeded, "text and numbers don't convert" )
    return
  }
  // The whole resulting shape counts: axes S leaves out keep their extent.
  const target = buffer
    ? buffer.resizeTarget( { dim, storage } )
    : { dim: DimAsked( dim ), storage: kind, same: false }

  // Text is checked before anything changes.
  let text = 0
  if ( kind.text ) {
    const { longest } = kind
    const tooLong = ( value:string ) => !!longest && utf8Length( value ) > longest
    if ( values?.some( isNumber ) ) return machine.failText( TextFails.NotText )
    // Only a lower limit than the buffer has can be too short for what it holds.
    const lowered = buffer && longest && longest < ( buffer.storage.longest ?? Infinity )
    if ( lowered && !machine.work( buffer.size + ( buffer.textBytes >> 3 ) ) ) return
    if ( ( values as string[] )?.some( tooLong ) || ( lowered && buffer.data.some( tooLong ) ) ) {
      return machine.failText( TextFails.TooLong )
    }
    if ( values ) {
      // The bytes V will write, tiled or once.
      const cells = DimSize( target.dim )
      const lengths = values.map( value => utf8Length( value as string ) )
      const sum = ( list:number[] ) => list.reduce( ( a, b ) => a + b, 0 )
      const times = repeat ? Math.floor( cells / values.length ) : cells < values.length ? 0 : 1
      const rest = repeat ? cells % values.length : times ? 0 : cells
      text = times * sum( lengths ) + sum( lengths.slice( 0, rest ) )
    }
  }
  const finalName = isString( newName ) ? newName : buffer ? buffer.name : isString( key ) ? key : ""
  const renames = !!buffer && buffer.name !== finalName
  if ( !target.same || renames ) {
    const bytes = target.same ? 0 : StorageBytes( target.storage )
    if ( !machine.checkMatrix( buffer, target.dim, bytes, finalName, text + ( buffer?.textBytes || 0 ) ) ) return
    if ( !target.same && !machine.work( DimSize( target.dim ) + ( buffer ? buffer.size : 0 ) ) ) return
  } else if ( text && !machine.memory.fits( MemoryPool.Matrix, text ) ) {
    return machine.failText( TextFails.OutOfMemory )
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
  if ( values && kind.text ) {
    const failure = MatrixWriteText( machine, buffer, values, { fill: repeat } )
    if ( failure ) return machine.failText( failure )
  } else if ( values ) {
    MatrixWrite( buffer, { data: values as number[], fill: repeat, meter: machine.meter } )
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

