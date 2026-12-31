//
// What a program may keep in memory (limits.maxMemory and the per-pool limits).
//
// JavaScript doesn't say what an object takes, so the figures are estimates:
// the sizes of what is stored, plus a fixed allowance per object and per line,
// checked before the memory is used. Mirrors cxx/include/Memory.h.
//
export enum MemoryPool {
  Work = "work",             // the running line, and queued work
  Matrix = "matrix",         // buffers a program made or resized, and watches on them
  Procedure = "procedure",   // procedure and block bodies, stored or running
  Stream = "stream",         // gggsx streams
}

// Allowance for an object's own fields, its list slot and its name entry.
export const MemoryPerObject = 160
// ...for each stored line...
export const MemoryPerLine = 40
// ...and for each queued one.
export const MemoryPerQueued = 200

export type MemoryLimits = {
  maxMemory?:number
  maxMatrixMemory?:number
  maxProcedureMemory?:number
  maxStreamMemory?:number
}

const poolLimits:{ [ key in MemoryPool ]?:keyof MemoryLimits } = {
  [MemoryPool.Matrix]: "maxMatrixMemory",
  [MemoryPool.Procedure]: "maxProcedureMemory",
  [MemoryPool.Stream]: "maxStreamMemory",
}

export const linesMemory = ( lines:string[] ) =>
  lines.reduce( ( bytes, line ) => bytes + line.length + MemoryPerLine, MemoryPerObject )

export class MemoryBudget {
  private pools = new Map<MemoryPool,number>()
  private charges = new Map<object,{ pool:MemoryPool, bytes:number }>()

  // Limits are read each time, so a host may change or replace them.
  constructor( private limits:() => MemoryLimits ) {}

  // Bytes held, in one pool or in all.
  used( pool?:MemoryPool ) : number {
    if ( pool ) return this.pools.get( pool ) || 0
    let total = 0
    for ( const bytes of this.pools.values() ) total += bytes
    return total
  }

  // Whether `bytes` more fit both the pool and the total. A limit of 0 (or
  // none) is no limit.
  fits( pool:MemoryPool, bytes:number ) : boolean {
    const name = poolLimits[pool]
    const limit = name && this.limits()[name]
    const { maxMemory } = this.limits()
    return ( !limit || this.used( pool ) + bytes <= limit )
      && ( !maxMemory || this.used() + bytes <= maxMemory )
  }

  // Set what `owner` holds, in place of what it held. False, changing nothing,
  // when the difference doesn't fit.
  charge( owner:object, pool:MemoryPool, bytes:number ) : boolean {
    const held = this.charges.get( owner )?.bytes || 0
    if ( bytes > held && !this.fits( pool, bytes - held ) ) return false
    this.pools.set( pool, this.used( pool ) + bytes - held )
    if ( bytes ) this.charges.set( owner, { pool, bytes } )
    else this.charges.delete( owner )
    return true
  }

  // Add to what `owner` holds, or with a negative number give some of it back.
  add( owner:object, pool:MemoryPool, bytes:number ) : boolean {
    return this.charge( owner, pool, Math.max( 0, ( this.charges.get( owner )?.bytes || 0 ) + bytes ) )
  }

  release( owner:object ) {
    const held = this.charges.get( owner )
    if ( held ) this.charge( owner, held.pool, 0 )
  }

  clear() {
    this.pools.clear()
    this.charges.clear()
  }
}
