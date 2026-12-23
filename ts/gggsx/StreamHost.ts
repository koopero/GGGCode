import { HexEncodings, GGG } from "../ggg/Language"
import ParseData from "../ggg/ParseData"
import { stepFloor } from "../common/math"
import { FormatNumber } from "../ggg/Format"
import type Machine from "../ggg/Machine"
import { Stream, TStream } from "./Stream"

//
// gggsx host binding (docs/gggsx.md#host-binding).
//
// A host offers named sources and sinks; a program binds a stream to one with
// S30 M"name". The host then pushes bytes into a source, which decode into
// values with the stream's encoding, and pulls bytes out of a sink, which
// encode the values the program pushed. Values are all the language ever sees.
//
//   offerStream( machine, "input", "source" )
//   offerStream( machine, "output", "sink" )
//   machine.run( 'S30 L"in" M"input" E"0G" S64' )
//   streamPush( machine, "input", bytes )   // all or nothing, like S20
//   streamEnd( machine, "input" )
//   streamPull( machine, "output" )         // -> Uint8Array, drained
//

export type StreamBindingKind = "source" | "sink"

export enum StreamEvents {
  // A program bound a stream to an offered name: { name, kind, stream }.
  Bind = "gggsx.bind",
  // Values were pushed into a stream bound to a sink: { name, stream }.
  Sink = "gggsx.sink",
}

type Binding = {
  name: string
  kind: StreamBindingKind
  stream?: Stream
}

const bindings = new WeakMap<object, Map<string, Binding>>()

function bindingsOf( machine:Machine ) : Map<string, Binding> {
  let map = bindings.get( machine )
  if ( !map ) bindings.set( machine, map = new Map() )
  return map
}

// Declare a source or sink a program may bind to. Offering a name again
// changes its kind and keeps any stream already bound.
export function offerStream( machine:Machine, name:string, kind:StreamBindingKind ) {
  const map = bindingsOf( machine )
  const existing = map.get( name )
  if ( existing ) existing.kind = kind
  else map.set( name, { name, kind } )
}

export function offeredStream( machine:Machine, name:string ) : StreamBindingKind | undefined {
  return bindingsOf( machine ).get( name )?.kind
}

// The stream a program has bound to `name`, if any.
export function boundStream( machine:Machine, name:string ) : Stream | undefined {
  const binding = bindingsOf( machine ).get( name )
  const stream = binding?.stream
  // A machine reset drops every stream; the host's offer stays.
  if ( stream && machine.getRegisterList( TStream ).list[ stream.index ] !== stream ) binding!.stream = undefined
  return binding?.stream
}

export function streamBindingNames( machine:Machine, kind?:StreamBindingKind ) : string[] {
  return [ ...bindingsOf( machine ).values() ]
    .filter( b => !kind || b.kind === kind )
    .map( b => b.name )
}

// Called by S30 M: attach `stream` to an offered name. A name holds one
// stream; binding it again moves it. False when the host offers no such name.
export function bindStream( machine:Machine, name:string, stream:Stream ) : boolean {
  const map = bindingsOf( machine )
  const binding = map.get( name )
  if ( !binding ) return false
  for ( const other of map.values() ) {
    if ( other.stream === stream && other !== binding ) other.stream = undefined
  }
  if ( binding.stream && binding.stream !== stream ) binding.stream.binding = undefined
  binding.stream = stream
  stream.binding = name
  stream.pendingText = ""
  stream.pendingBytes = new Uint8Array( 0 )
  machine.emit( StreamEvents.Bind, { name, kind: binding.kind, stream } )
  return true
}

// Called by S20 after a successful push, so a host can pull from sinks as soon
// as there is something in them.
export function notifyStreamPush( machine:Machine, stream:Stream ) {
  if ( !stream.binding ) return
  const binding = bindingsOf( machine ).get( stream.binding )
  if ( binding?.kind === "sink" ) machine.emit( StreamEvents.Sink, { name: binding.name, stream } )
}

// The letter after the 0 prefix ("G", "I", "H", "J"), or "V" for decimal.
export function streamEncoding( stream:Stream ) : string {
  const code = stream.encoding || stream.storage?.encoding || GGG.Value
  return code.length > 1 && code[0] === "0" ? code[1] : code
}

// --- decoding (sources) ------------------------------------------------------

type Decoded = { values:number[], pendingText:string, pendingBytes:Uint8Array }

const utf8 = new TextDecoder( "utf-8" )

// Bytes up to the last complete UTF-8 sequence; a split character waits for the
// next chunk instead of decoding as garbage.
function completeUtf8( bytes:Uint8Array ) : number {
  let i = bytes.length
  let back = 0
  while ( i > 0 && back < 4 && ( bytes[ i - 1 ] & 0xc0 ) === 0x80 ) { i--; back++ }
  if ( i === 0 ) return bytes.length
  const lead = bytes[ i - 1 ]
  const need = lead >= 0xf0 ? 4 : lead >= 0xe0 ? 3 : lead >= 0xc0 ? 2 : 1
  return need > back + 1 ? i - 1 : bytes.length
}

function concatBytes( a:Uint8Array, b:Uint8Array ) : Uint8Array {
  if ( !a.length ) return b
  const out = new Uint8Array( a.length + b.length )
  out.set( a )
  out.set( b, a.length )
  return out
}

// A token that is one number (or a hex list), and nothing else: a range, a
// reference or a number with text after it is not. The same forms as
// parseStreamToken in cxx/include/StreamCommands.h.
const numberToken = /^[+-]?(?:[ZKN]|π|τ|φ|γ|∞|∅|0[XGHIJ][0-9A-F]+|(?:\d+\.?\d*|\.\d+)(?:E[+-]?\d+)?)$/i

// Decimal text: numbers separated by commas or whitespace, each read with the
// language's own value parser (so 0X10, K and π work too). A token cut off at
// the end of a chunk waits for the next one; at the end of the stream it is
// read as it stands. Tokens that are not numbers are skipped.
function decodeText( text:string, final:boolean ) : { values:number[], pending:string } {
  const parts = text.split( /[\s,]+/ )
  const pending = final ? "" : parts.pop()!
  const values:number[] = []
  for ( const part of parts ) {
    if ( !numberToken.test( part ) ) continue
    const [ parsed ] = ParseData( part )
    for ( const p of parsed ) if ( typeof p === "number" ) values.push( p )
  }
  return { values, pending }
}

function decode( stream:Stream, data:Uint8Array|string|number[], final:boolean ) : Decoded {
  const pendingText = stream.pendingText || ""
  const pendingBytes = stream.pendingBytes || new Uint8Array( 0 )

  if ( Array.isArray( data ) ) return { values: data.slice(), pendingText, pendingBytes }

  const letter = streamEncoding( stream )
  if ( letter === GGG.Value || typeof data === "string" ) {
    let text:string
    let bytesLeft = new Uint8Array( 0 )
    if ( typeof data === "string" ) {
      text = data
    } else {
      const bytes = concatBytes( pendingBytes, data )
      const end = final ? bytes.length : completeUtf8( bytes )
      text = utf8.decode( bytes.subarray( 0, end ) )
      bytesLeft = bytes.slice( end )
    }
    const { values, pending } = decodeText( pendingText + text, final )
    return { values, pendingText: pending, pendingBytes: bytesLeft }
  }

  const values:number[] = []
  for ( const byte of data ) {
    switch ( letter ) {
      case HexEncodings.HexList2: values.push( byte ); break
      case HexEncodings.HexNorm2: values.push( byte / 255 ); break
      case HexEncodings.HexList1: values.push( byte >> 4, byte & 15 ); break
      case HexEncodings.HexNorm1: values.push( ( byte >> 4 ) / 15, ( byte & 15 ) / 15 ); break
    }
  }
  return { values, pendingText, pendingBytes }
}

// Push host data into the stream bound to source `name`. Bytes decode with the
// stream's encoding; a string is always decimal text; an array of numbers goes
// in as values. All or
// nothing, like S20: on false nothing was taken (not bound, full, or ended),
// and the host may retry the same data later.
export function streamPush( machine:Machine, name:string, data:Uint8Array|string|number[] ) : boolean {
  const stream = boundStream( machine, name )
  if ( !stream ) return false
  const decoded = decode( stream, data, false )
  if ( !stream.push( decoded.values ) ) return false
  stream.pendingText = decoded.pendingText
  stream.pendingBytes = decoded.pendingBytes
  return true
}

// The source has no more data: read any number still waiting for a delimiter,
// then mark the stream ended. False when nothing is bound or the last number
// doesn't fit (the stream is left open so the host can retry).
export function streamEnd( machine:Machine, name:string ) : boolean {
  const stream = boundStream( machine, name )
  if ( !stream ) return false
  if ( stream.ended ) return true
  const decoded = decode( stream, new Uint8Array( 0 ), true )
  if ( !stream.push( decoded.values ) ) return false
  stream.pendingText = ""
  stream.pendingBytes = new Uint8Array( 0 )
  stream.ended = true
  return true
}

// --- encoding (sinks) --------------------------------------------------------

// stepFloor( value, div ) clamped to 0..max; NaN and negatives give 0. The same
// rule G10 E and S10 E use for hex lists.
function quantize( value:number, div:number, max:number ) : number {
  const q = stepFloor( value, div )
  return !( q > 0 ) ? 0 : q > max ? max : q
}

const utf8Encoder = new TextEncoder()

// Drain up to `max` values from the stream bound to sink `name` and encode them
// with its encoding: one byte per value for 0G/0H, two values per byte for
// 0I/0J (an odd last value waits for its pair), and decimal text with one value
// per line for V. Empty when nothing is bound or waiting.
export function streamPull( machine:Machine, name:string, max:number = Infinity ) : Uint8Array {
  const stream = boundStream( machine, name )
  if ( !stream ) return new Uint8Array( 0 )
  const letter = streamEncoding( stream )
  const nibbles = letter === HexEncodings.HexList1 || letter === HexEncodings.HexNorm1
  let count = Math.min( max, stream.available )
  if ( nibbles ) count -= count % 2
  const values = stream.peek( 0, count )
  stream.drain( values.length )

  switch ( letter ) {
    case HexEncodings.HexList2:
      return Uint8Array.from( values, v => quantize( v, 1, 255 ) )
    case HexEncodings.HexNorm2:
      return Uint8Array.from( values, v => quantize( v, 255, 255 ) )
    case HexEncodings.HexList1:
    case HexEncodings.HexNorm1: {
      const div = letter === HexEncodings.HexNorm1 ? 15 : 1
      const out = new Uint8Array( values.length / 2 )
      for ( let i = 0; i < out.length; i++ )
        out[i] = ( quantize( values[ 2 * i ], div, 15 ) << 4 ) | quantize( values[ 2 * i + 1 ], div, 15 )
      return out
    }
    default:
      return utf8Encoder.encode( values.map( v => FormatNumber( v ) + "\n" ).join( "" ) )
  }
}
