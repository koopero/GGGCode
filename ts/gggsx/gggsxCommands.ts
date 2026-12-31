import { isNumber, isString, toInt, utf8Length } from "../common/util"
import { GGG, GGGFail, Hooks, Command, Commands, ArgType, HookArgs, CommandConvention as CC } from "../ggg/Language"
import Matrix from "../ggg/Matrix"
import { MemoryPool } from "../ggg/Memory"
import { MatrixRegisterDomain, StorageDomain, EncodingDomain } from "../ggggx/Domains"
import { ggggxEncodingOptions } from "../ggggx/GXLanguage"
import { textLineEnd } from "../ggggx/MatrixRead"
import { MatrixFillText } from "../ggggx/MatrixWrite"
import { StorageGet, StorageTypes } from "../ggggx/Storage"
import { Stream, TStream, StreamRegisterDomain, chargeStream, drainStream, pushTexts, streamMemory } from "./Stream"
import { bindStream, notifyStreamPush, offeredStream } from "./StreamHost"

//
// gggsx -- stream commands (docs/gggsx.md). Numbers follow the shared
// CommandConvention: S1 list, S8 describe, S10 read, S15 drain, S20 push,
// S25 peek, S30 open.
//
// Reading never consumes: S10 and S25 copy from the head and leave the stream
// as it was, and only S15 removes values. S25 reports what it found in a status
// buffer, so the branching stays with T9/T21 and gggtx never sees a stream.
//

export { Stream, TStream, StreamRegisterDomain } from "./Stream"
export {
  offerStream, offeredStream, boundStream, streamBindingNames,
  streamPush, streamEnd, streamPull, StreamEvents,
} from "./StreamHost"
export type { StreamBindingKind } from "./StreamHost"

const gggsxPrefix = "S"

export enum gggsxCodes {
  List = `${gggsxPrefix}${CC.List}`,
  ListResponse = `${gggsxPrefix}${CC.ListResponse}`,
  Describe = `${gggsxPrefix}${CC.Describe}`,
  Read = `${gggsxPrefix}${CC.Read}`,
  Drain = `${gggsxPrefix}${CC.Drain}`,
  Push = `${gggsxPrefix}${CC.Write}`,
  Peek = `${gggsxPrefix}${CC.Watch}`,
  Open = `${gggsxPrefix}${CC.Init}`,
}

type Ref = string | number | undefined

// R selects by index or name; a number or a string from the value stream. NaN
// names nothing.
const refFrom = ( value:any ) : Ref =>
  isString( value ) ? value : !isNumber( value ) ? undefined : Number.isNaN( value ) ? -1 : toInt( value )

// The same encodings as G10's E. Anything unknown is decimal.
const encodingFrom = ( value:any ) => ggggxEncodingOptions.get( value as string|number ) || ggggxEncodingOptions.get( GGG.Value )

const findStream = ( machine:any, ref:Ref ) : Stream | undefined =>
  ref === undefined ? undefined : machine.getRegisterList( TStream ).get( ref ) as Stream | undefined

const findMatrix = ( machine:any, ref:Ref ) : Matrix | undefined =>
  ref === undefined ? undefined : machine.getMatrix( ref )

// V for a stream of numbers: numbers as they are, strings as their characters'
// code points (as P10 prints them).
const numbersFrom = ( values:(number|string)[] ) : number[] => {
  const numbers:number[] = []
  for ( const value of values ) {
    if ( isNumber( value ) ) numbers.push( value )
    else for ( const char of value ) numbers.push( char.codePointAt( 0 )! )
  }
  return numbers
}

// The work in moving texts: a unit for each, and one for every 8 bytes.
const textWork = ( texts:string[] ) => texts.reduce( ( sum, text ) => sum + 1 + ( utf8Length( text ) >> 3 ), 0 )

// --- S30 open -----------------------------------------------------------------

const OpenCommand : Command = {
  description: "Open a stream: create it, or empty an existing one",
  args: {
    [GGG.Register]: { description: "stream to reset (index or name)", domain: StreamRegisterDomain },
    [GGG.Alias]: { description: "name to give the stream", type: ArgType.String },
    [GGG.Size]: { description: "capacity in values (default and maximum: limits.maxStream)", type: ArgType.Number },
    [GGG.Storage]: { description: "storage type, as for G30", domain: StorageDomain },
    [GGG.Encoding]: { description: "encoding for a host binding (default from the storage type)", domain: EncodingDomain },
    [GGG.Rate]: { description: "rate in values per second for S8 to report (0: unset)", type: ArgType.Number },
    [GGG.Transform]: { description: "host source or sink to bind", type: ArgType.String },
  },
  [Hooks.Command]: ( { state } ) => {
    state.ref = undefined
    state.newName = undefined
    state.capacity = undefined
    state.storage = undefined
    state.encoding = undefined
    state.rate = undefined
    state.binding = undefined
  },
  [Hooks.Value]: ( { state, code, value } ) => {
    switch ( code ) {
      case GGG.Register: state.ref = refFrom( value ); break
      case GGG.Alias: if ( isString( value ) ) state.newName = value; break
      case GGG.Size: if ( isNumber( value ) ) state.capacity = Math.max( 0, toInt( value ) ); break
      case GGG.Storage: state.storage = value; break
      case GGG.Encoding: state.encoding = encodingFrom( value ); break
      case GGG.Rate: if ( isNumber( value ) ) state.rate = value > 0 ? value : 0; break
      case GGG.Transform: if ( isString( value ) ) state.binding = value; break
    }
  },
  [Hooks.End]: ( { machine, state } ) => {
    const { maxStream, maxRegisters } = machine.limits
    const list = machine.getRegisterList( TStream )

    // M binds to a source or sink the host offers (StreamHost.ts).
    if ( state.binding !== undefined && !offeredStream( machine, state.binding ) ) {
      return machine.outputFail( GGGFail.StreamNotFound, "no such host binding" )
    }
    // T0 is a storage too: Array.
    const storage = state.storage === undefined ? undefined
      : state.storage === "" || Number.isNaN( state.storage ) ? null : StorageGet( state.storage ) || null
    if ( storage === null ) return machine.outputFail( GGGFail.LimitExceeded, "unknown storage" )

    // Select with R; with no R, by the name being assigned, so a bare
    // S30 L"s" run twice resets one stream rather than making two (as T10 does).
    let stream = findStream( machine, state.ref )
    if ( !stream && state.ref !== undefined && state.newName === undefined ) {
      return machine.outputFail( GGGFail.StreamNotFound )
    }
    if ( !stream && state.newName !== undefined ) stream = list.named[ state.newName ]

    const capacity = state.capacity ?? ( stream ? undefined : maxStream )
    if ( maxStream && capacity !== undefined && capacity > maxStream ) {
      return machine.abortRun( GGGFail.LimitExceeded, "stream too large" )
    }

    if ( !stream && maxRegisters && list.list.length >= maxRegisters ) {
      return machine.abortRun( GGGFail.LimitExceeded, "too many streams" )
    }

    // Take the memory before making anything. A new ring has to fit beside the
    // old one; a rename takes only what the name grows by.
    const realloc = !stream || state.capacity !== undefined || state.storage !== undefined
    const finalName = state.newName ?? stream?.name ?? ""
    const bytes = streamMemory( capacity ?? stream?.capacity ?? 0, storage ?? stream?.storage ?? StorageTypes.get( 0 )!, finalName )
    const more = realloc ? bytes : Math.max( 0, finalName.length - stream!.name.length )
    if ( !machine.memory.fits( MemoryPool.Stream, more ) ) {
      return machine.abortRun( GGGFail.LimitExceeded, "out of memory" )
    }
    if ( realloc && !machine.work( capacity ?? stream!.capacity ) ) return

    if ( stream ) {
      stream.reset( state.capacity, state.storage )
      if ( state.newName !== undefined && stream.name !== state.newName ) list.setItemName( stream, state.newName )
    } else {
      stream = new Stream( capacity ?? 0, state.storage )
      list.add( stream, state.newName !== undefined ? { name: state.newName } : undefined )
    }

    chargeStream( machine, stream )

    if ( state.encoding ) stream.encoding = state.encoding.encoding
    // A rate describes the stream, so it survives resets until a new J replaces it.
    if ( state.rate !== undefined ) stream.rate = state.rate
    if ( state.binding !== undefined ) bindStream( machine, state.binding, stream )
    machine.outputOk()
  },
}

// --- S20 push -----------------------------------------------------------------

// The values for a stream of text: every one a text it can hold.
const pushToText = ( machine:any, stream:Stream, values:(number|string)[] ) : boolean => {
  for ( const value of values ) {
    const why = stream.refusal( value )
    if ( why ) { machine.failText( why ); return false }
  }
  const texts = values as string[]
  if ( !machine.work( textWork( texts ) ) ) return false
  const pushed = pushTexts( machine, stream, texts )
  if ( pushed === false ) machine.outputFail( GGGFail.StreamOverflow )
  else if ( pushed !== true ) machine.failText( pushed )
  return pushed === true
}

const pushToNumbers = ( machine:any, stream:Stream, values:(number|string)[] ) : boolean => {
  const numbers = numbersFrom( values )
  if ( !machine.work( numbers.length ) ) return false
  if ( stream.push( numbers ) ) return true
  machine.outputFail( GGGFail.StreamOverflow )
  return false
}

const PushCommand : Command = {
  description: "Push values onto the end of a stream; all or nothing",
  keepsValues: true,
  args: {
    [GGG.Register]: { description: "stream (index or name)", domain: StreamRegisterDomain },
    [GGG.Value]: { description: "values to append, in order; texts for a stream of text", format: "comma-list:data;one-or-more" },
    [GGG.Repeat]: { description: "end the stream after these values", type: ArgType.Number },
  },
  [Hooks.Command]: ( { state } ) => {
    state.ref = undefined
    state.values = []
    state.end = false
  },
  [Hooks.Value]: ( { state, code, value } ) => {
    switch ( code ) {
      case GGG.Register: state.ref = refFrom( value ); break
      case GGG.Value: if ( isNumber( value ) || isString( value ) ) state.values.push( value ); break
      case GGG.Repeat: state.end = !!value; break
    }
  },
  [Hooks.End]: ( { machine, state } ) => {
    const stream = findStream( machine, state.ref )
    if ( !stream ) return machine.outputFail( GGGFail.StreamNotFound )
    const held = stream.available
    if ( !( stream.isText ? pushToText : pushToNumbers )( machine, stream, state.values ) ) return
    if ( state.end ) stream.ended = true
    if ( stream.available > held ) notifyStreamPush( machine, stream )
    machine.outputOk()
  },
}

// --- S25 peek -----------------------------------------------------------------

const PeekCommand : Command = {
  description: "Copy the head of a stream into a buffer and write a status; never consumes",
  args: {
    [GGG.Register]: { description: "stream (index or name)", domain: StreamRegisterDomain },
    [GGG.Target]: { description: "window buffer to fill (index or name)", domain: MatrixRegisterDomain },
    [GGG.Status]: { description: "status buffer: ready, copied, ended (as many cells as it has)", domain: MatrixRegisterDomain },
    [GGG.Offset]: { description: "offset from the head to start at", type: ArgType.Number },
  },
  [Hooks.Command]: ( { state } ) => {
    state.ref = undefined
    state.window = undefined
    state.status = undefined
    state.offset = 0
  },
  [Hooks.Value]: ( { state, code, value } ) => {
    switch ( code ) {
      case GGG.Register: state.ref = refFrom( value ); break
      case GGG.Target: state.window = refFrom( value ); break
      case GGG.Status: state.status = refFrom( value ); break
      case GGG.Offset: if ( isNumber( value ) ) state.offset = Math.max( 0, toInt( value ) ); break
    }
  },
  [Hooks.End]: ( { machine, state } ) => {
    const stream = findStream( machine, state.ref )
    if ( !stream ) return machine.outputFail( GGGFail.StreamNotFound )
    const window = findMatrix( machine, state.window )
    if ( !window ) return machine.outputFail( GGGFail.BufferNotFound )
    const status = state.status === undefined ? undefined : findMatrix( machine, state.status )
    if ( state.status !== undefined && !status ) return machine.outputFail( GGGFail.BufferNotFound )
    if ( status?.isText ) return machine.outputFail( GGGFail.LimitExceeded, "a buffer holds text" )
    if ( window.isText !== stream.isText ) return machine.outputFail( GGGFail.LimitExceeded, "text and numbers don't convert" )

    const copied = stream.span( state.offset, window.size )
    if ( stream.isText ) {
      if ( !MatrixFillText( machine, window, stream.peekText( state.offset, window.size ) ) ) return
    } else {
      if ( !machine.work( copied ) ) return
      if ( copied ) window.write( stream.peek( state.offset, window.size ), 0 )
    }
    if ( status ) {
      // ready is computed here because the language has no comparisons.
      const report = [ copied === window.size ? 1 : 0, copied, stream.ended ? 1 : 0 ]
      status.write( report.slice( 0, status.size ), 0 )
    }
    machine.outputOk()
  },
}

// --- S8 describe -----------------------------------------------------------------

const DescribeCommand : Command = {
  description: "Write a stream's description into a buffer; never consumes",
  args: {
    [GGG.Register]: { description: "stream (index or name)", domain: StreamRegisterDomain },
    [GGG.Target]: { description: "buffer to fill: available, capacity, ended, rate (as many cells as it has)", domain: MatrixRegisterDomain },
  },
  [Hooks.Command]: ( { state } ) => {
    state.ref = undefined
    state.target = undefined
  },
  [Hooks.Value]: ( { state, code, value } ) => {
    switch ( code ) {
      case GGG.Register: state.ref = refFrom( value ); break
      case GGG.Target: state.target = refFrom( value ); break
    }
  },
  [Hooks.End]: ( { machine, state } ) => {
    const stream = findStream( machine, state.ref )
    if ( !stream ) return machine.outputFail( GGGFail.StreamNotFound )
    const target = findMatrix( machine, state.target )
    if ( !target ) return machine.outputFail( GGGFail.BufferNotFound )
    if ( target.isText ) return machine.outputFail( GGGFail.LimitExceeded, "a buffer holds text" )
    // ended is computed here because the language has no comparisons; the rate
    // is reported as S30 J declared it, 0 when unset.
    const report = [ stream.available, stream.capacity, stream.ended ? 1 : 0, stream.rate ]
    const cells = report.slice( 0, target.size )
    if ( cells.length ) target.write( cells, 0 )
    machine.outputOk()
  },
}

// --- S15 drain ----------------------------------------------------------------

const DrainCommand : Command = {
  description: "Remove values from the head of a stream",
  args: {
    [GGG.Register]: { description: "stream (index or name)", domain: StreamRegisterDomain },
    [GGG.Size]: { description: "how many values to remove (default all)", type: ArgType.Number },
  },
  [Hooks.Command]: ( { state } ) => {
    state.ref = undefined
    state.count = Infinity
  },
  [Hooks.Value]: ( { state, code, value } ) => {
    switch ( code ) {
      case GGG.Register: state.ref = refFrom( value ); break
      case GGG.Size: if ( isNumber( value ) ) state.count = toInt( value ); break
    }
  },
  [Hooks.End]: ( { machine, state } ) => {
    const stream = findStream( machine, state.ref )
    if ( !stream ) return machine.outputFail( GGGFail.StreamNotFound )
    drainStream( machine, stream, state.count )
    machine.outputOk()
  },
}

// --- S10 read -----------------------------------------------------------------

const ReadCommand : Command = {
  description: "Read a stream back as a replayable S20 push; never consumes",
  args: {
    [GGG.Register]: { description: "stream (index or name)", domain: StreamRegisterDomain },
    [GGG.Offset]: { description: "offset from the head", type: ArgType.Number },
    [GGG.Size]: { description: "how many values (default the rest)", type: ArgType.Number },
    [GGG.Encoding]: { description: "output encoding, as for G10", domain: EncodingDomain },
  },
  responds: {
    [gggsxCodes.Push]: "Replayable stream push.",
    OK: "Stream read successfully.",
  },
  [Hooks.Command]: ( { state } ) => {
    state.ref = undefined
    state.offset = 0
    state.count = Infinity
    state.encoding = undefined
  },
  [Hooks.Value]: ( { state, code, value } ) => {
    switch ( code ) {
      case GGG.Register: state.ref = refFrom( value ); break
      case GGG.Offset: if ( isNumber( value ) ) state.offset = Math.max( 0, toInt( value ) ); break
      case GGG.Size: if ( isNumber( value ) ) state.count = Math.max( 0, toInt( value ) ); break
      case GGG.Encoding: state.encoding = encodingFrom( value ); break
    }
  },
  [Hooks.End]: ( { machine, state } ) => {
    const stream = findStream( machine, state.ref )
    if ( !stream ) return machine.outputFail( GGGFail.StreamNotFound )
    const line = ( data:(number|string)[], encoding:string ) => machine.output( {
      command: gggsxCodes.Push,
      args: [
        { code: GGG.Register, data: stream.index },
        { code: GGG.Value, data, encoding },
      ],
      eol: true,
    } )
    if ( stream.isText ) {
      // Always quoted, whatever E asks for, and split so that a line can replay.
      const texts = stream.peekText( state.offset, state.count )
      if ( !machine.work( textWork( texts ) ) ) return
      const lineEnd = textLineEnd( i => texts[i] )
      for ( let at = 0; at < texts.length; ) {
        const end = lineEnd( at, texts.length )
        line( texts.slice( at, end ), stream.storage.encoding )
        at = end
      }
      return machine.outputOk()
    }
    if ( !machine.work( stream.span( state.offset, state.count ) ) ) return
    const values = stream.peek( state.offset, state.count )
    if ( values.length ) line( values, state.encoding?.encoding || stream.storage.encoding )
    machine.outputOk()
  },
}

// --- S1 list ------------------------------------------------------------------

const ListCommand : Command = {
  description: "List streams",
  responds: {
    [gggsxCodes.ListResponse]: "Stream list header; one comment line per stream follows.",
    OK: "Streams listed successfully.",
  },
  [Hooks.End]: ( { machine } ) => {
    machine.output( { code: gggsxCodes.ListResponse, comment: "List streams", eol: true } )
    for ( const stream of machine.getRegisterList( TStream ).values() as Stream[] ) {
      const key = stream.index + ( stream.name ? `|${JSON.stringify( stream.name )}` : "" )
      const ended = stream.ended ? " ended" : ""
      machine.output( { comment: `${key}: ${stream.available}/${stream.capacity}${ended}`, eol: true } )
    }
    machine.outputOk()
  },
}

export const gggsxCommands : Commands = {
  [gggsxCodes.List]: ListCommand,
  [gggsxCodes.Describe]: DescribeCommand,
  [gggsxCodes.Read]: ReadCommand,
  [gggsxCodes.Drain]: DrainCommand,
  [gggsxCodes.Push]: PushCommand,
  [gggsxCodes.Peek]: PeekCommand,
  [gggsxCodes.Open]: OpenCommand,
}

export default gggsxCommands
