import { isString, utf8Length } from "../common/util"
import Matrix, { TextFails } from "../ggg/Matrix"
import { MemoryPerObject, MemoryPool } from "../ggg/Memory"
import { StorageBytes, StorageProps, StorageType } from "../ggggx/Storage"
import {
  EnumDomainKind,
  enumDomain,
} from "../ggg/EnumRepository"

//
// gggsx streams: first-in, first-out queues of values (see docs/gggsx.md).
//
// A stream is a ring over a one-axis Matrix, so values pass through the same
// storage types (clamping, quantizing) as a G30 buffer of that storage. Every
// position the language sees is relative to the head: 0 is the oldest value
// still held, and the ring underneath is never visible.
//
// A stream of Text storage holds a text in each place instead of a number.
//

export enum GGGSXEnumGroupIndex {
  StreamRegister = 21,
}

// Register-class key for streams, like TProcedure for procedure bodies. Streams
// share the R index/name addressing rule but have their own names. Only
// programs open them, so a machine reset drops the whole list.
export const TStream = { name: "TStream", programMade: true }

export const StreamRegisterDomain = enumDomain(
  GGGSXEnumGroupIndex.StreamRegister,
  "gggsx.stream",
  EnumDomainKind.Reference,
  machine => machine.getRegisterList( TStream ),
  "Live stream register index/name pairs.",
)

// What a stream takes from the stream pool: its ring, two objects (the stream
// and the matrix under it) and its name. Mirrors streamBytes in
// cxx/include/StreamCommands.h.
export const streamMemory = ( capacity:number, storage:StorageType, name:string ) =>
  capacity * StorageBytes( storage ) + 2 * MemoryPerObject + name.length

export class Stream {
  name:string = ""
  index:number = -1
  ring:Matrix
  head:number = 0
  available:number = 0
  ended:boolean = false
  // S30 J: the stream's rate in values per second, 0 when unset. Descriptive
  // metadata only: it never changes what a stream holds or how it moves.
  rate:number = 0
  encoding:string = ""
  // Host binding (StreamHost.ts): the offered name this stream is bound to,
  // and decimal-source input still waiting for a delimiter.
  binding?:string
  pendingText:string = ""
  pendingBytes:Uint8Array = new Uint8Array( 0 )

  // A matrix has at least one cell, so a stream that holds nothing says so here.
  constructor( public capacity:number, storage?:StorageProps ) {
    this.ring = new Matrix( { dim: [ capacity ], storage } )
  }

  get free() : number {
    return this.ended ? 0 : this.capacity - this.available
  }

  get storage() {
    return this.ring.storage
  }

  // Its values are text: pushText and peekText reach them, and push and peek
  // do nothing.
  get isText() : boolean {
    return this.ring.isText
  }

  // Why a value can't go in a stream of text.
  refusal( value:unknown ) : TextFails|undefined {
    const { longest } = this.storage
    if ( !isString( value ) ) return TextFails.NotText
    if ( longest && utf8Length( value ) > longest ) return TextFails.TooLong
  }

  // Empty `count` texts from the head, so that they take no memory.
  private forget( count:number ) {
    if ( !this.isText ) return
    for ( let i = 0; i < count; i++ ) this.ring.writeText( "", ( this.head + i ) % this.capacity )
  }

  // Empty the stream and clear `ended`; a new capacity or storage reallocates.
  reset( capacity?:number, storage?:StorageProps ) {
    if ( capacity !== undefined || storage !== undefined ) {
      this.capacity = capacity ?? this.capacity
      this.ring = new Matrix( {
        dim: [ this.capacity ],
        // Matrix takes a storage name or index, not the resolved type.
        storage: storage ?? this.ring.storage.name as StorageProps,
      } )
    } else {
      this.forget( this.available )
    }
    this.head = 0
    this.available = 0
    this.ended = false
    this.pendingText = ""
    this.pendingBytes = new Uint8Array( 0 )
  }

  // All or nothing: false (and nothing appended) when the values don't fit.
  push( values:number[] ) : boolean {
    if ( values.length > this.free || this.isText ) return false
    const { capacity } = this
    for ( const value of values ) {
      this.ring.write( [ value ], ( this.head + this.available ) % capacity )
      this.available++
    }
    return true
  }

  // As push, for a stream of text. The machine counts the memory: pushTexts.
  pushText( texts:string[] ) : boolean {
    if ( !this.isText || texts.length > this.free || texts.some( text => this.refusal( text ) ) ) return false
    for ( const text of texts ) {
      this.ring.writeText( text, ( this.head + this.available ) % this.capacity )
      this.available++
    }
    return true
  }

  // How many values a peek of up to `count` from `offset` would give.
  span( offset:number = 0, count:number = Infinity ) : number {
    return Math.max( 0, Math.min( count, this.available - Math.max( 0, offset ) ) )
  }

  // Up to `count` values starting `offset` after the head; never consumes.
  peek( offset:number = 0, count:number = Infinity ) : number[] {
    const start = Math.max( 0, offset )
    const n = this.span( offset, count )
    const out:number[] = []
    if ( this.isText ) return out
    for ( let i = 0; i < n; i++ ) {
      out.push( this.ring.readIndex( ( this.head + start + i ) % this.capacity, 0 ) )
    }
    return out
  }

  // As peek, for a stream of text.
  peekText( offset:number = 0, count:number = Infinity ) : string[] {
    const start = Math.max( 0, offset )
    const n = this.isText ? this.span( offset, count ) : 0
    return Array.from( { length: n }, ( _, i ) => this.ring.readText( ( this.head + start + i ) % this.capacity ) || "" )
  }

  // Remove up to `count` values from the head; returns how many went.
  drain( count:number = Infinity ) : number {
    const n = Math.max( 0, Math.min( count, this.available ) )
    this.forget( n )
    if ( this.capacity ) this.head = ( this.head + n ) % this.capacity
    this.available -= n
    return n
  }
}

// Bring a stream's memory up to date with its shape, name and texts.
export function chargeStream( machine:any, stream:Stream ) {
  machine.memory.charge( stream, MemoryPool.Stream,
    streamMemory( stream.capacity, stream.storage, stream.name ) + stream.ring.textBytes )
}

// Put texts on the end of a stream, all or nothing, and count their memory.
// False when they don't fit the stream; the caller has asked stream.refusal().
export function pushTexts( machine:any, stream:Stream, texts:string[] ) : TextFails.OutOfMemory|boolean {
  if ( texts.length > stream.free ) return false
  const bytes = texts.reduce( ( sum, text ) => sum + utf8Length( text ), 0 )
  if ( !machine.memory.fits( MemoryPool.Stream, bytes ) ) return TextFails.OutOfMemory
  if ( !stream.pushText( texts ) ) return false
  chargeStream( machine, stream )
  return true
}

// Remove up to `count` values from the head, and give back what texts took.
export function drainStream( machine:any, stream:Stream, count?:number ) : number {
  const n = stream.drain( count )
  if ( n && stream.isText ) chargeStream( machine, stream )
  return n
}
