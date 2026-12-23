import Matrix from "../ggg/Matrix"
import { MemoryPerObject } from "../ggg/Memory"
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

  // Empty the stream and clear `ended`; a new capacity or storage reallocates.
  reset( capacity?:number, storage?:StorageProps ) {
    if ( capacity !== undefined || storage !== undefined ) {
      this.capacity = capacity ?? this.capacity
      this.ring = new Matrix( {
        dim: [ this.capacity ],
        // Matrix takes a storage name or index, not the resolved type.
        storage: storage ?? this.ring.storage.index,
      } )
    }
    this.head = 0
    this.available = 0
    this.ended = false
    this.pendingText = ""
    this.pendingBytes = new Uint8Array( 0 )
  }

  // All or nothing: false (and nothing appended) when the values don't fit.
  push( values:number[] ) : boolean {
    if ( values.length > this.free ) return false
    const { capacity } = this
    for ( const value of values ) {
      this.ring.write( [ value ], ( this.head + this.available ) % capacity )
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
    for ( let i = 0; i < n; i++ ) {
      out.push( this.ring.readIndex( ( this.head + start + i ) % this.capacity, 0 ) )
    }
    return out
  }

  // Remove up to `count` values from the head; returns how many went.
  drain( count:number = Infinity ) : number {
    const n = Math.max( 0, Math.min( count, this.available ) )
    if ( this.capacity ) this.head = ( this.head + n ) % this.capacity
    this.available -= n
    return n
  }
}
