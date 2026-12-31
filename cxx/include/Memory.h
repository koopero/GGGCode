#pragma once
#include "./Types.h"
#include "./ggg/Limits.h"
#include <cstddef>
#include <cstdint>
#include <memory>

//
// What a program may keep in memory (limits.maxMemory and the per-pool limits).
//
// Memory is reserved BEFORE it is allocated: on a small target without
// exceptions a vector or string that can't grow ends the process, so by then it
// is too late to refuse. The figures are the sizes of what is stored plus a
// fixed allowance per object, not the allocator's own count, so a host should
// leave some headroom between maxMemory and the memory it really has.
// Mirrors ts/ggg/Memory.ts.
//
namespace ggg {
  enum class MemoryPool {
    Work,        // the running line, and queued work
    Matrix,      // buffers a program made or resized, and watches on them
    Procedure,   // procedure and block bodies, stored or running
    Stream,      // gggsx streams
  };
  constexpr int MemoryPoolCount = 4;

  // Allowance for an object's own fields, its list slot and its name entry.
  constexpr size_t MemoryPerObject = 160;
  // ...and for each stored line.
  constexpr size_t MemoryPerLine = sizeof( String ) + 16;

  // What a buffer of `size` scalars takes from the matrix pool.
  inline size_t matrixBytes( Index size, size_t scalar, const String &name ) {
    return (size_t) ( size > 0 ? size : 1 ) * scalar + MemoryPerObject + name.size();
  }

  // Empty strings and vectors and give their memory back; clear() keeps it.
  template <class... C>
  inline void freeAll( C &... buffers ) {
    ( C().swap( buffers ), ... );
  }

  class MemoryBudget {
    friend class MemoryCharge;
    struct Pools { size_t used[ MemoryPoolCount ] = {}; };

    const MachineLimits &limits;
    // Shared with every charge: a host's matrix that a program resized may be
    // deleted after the machine, and gives its memory back then.
    std::shared_ptr<Pools> pools = std::make_shared<Pools>();

    static void release( Pools &from, MemoryPool pool, size_t bytes ) {
      size_t &used = from.used[ (int) pool ];
      used = bytes < used ? used - bytes : 0;
    }

    // A limit of 0 (or less) is no limit.
    static bool fits( size_t used, size_t more, Index limit ) {
      return limit <= 0 || ( used <= (size_t) limit && more <= (size_t) limit - used );
    }

  public:
    explicit MemoryBudget( const MachineLimits &_limits ) : limits( _limits ) {}
    MemoryBudget( const MemoryBudget & ) = delete;
    MemoryBudget & operator=( const MemoryBudget & ) = delete;

    size_t used( MemoryPool pool ) const { return pools->used[ (int) pool ]; }
    size_t used() const {
      size_t total = 0;
      for ( size_t bytes : pools->used ) total += bytes;
      return total;
    }

    Index limit( MemoryPool pool ) const {
      switch ( pool ) {
        case MemoryPool::Matrix:    return limits.maxMatrixMemory;
        case MemoryPool::Procedure: return limits.maxProcedureMemory;
        case MemoryPool::Stream:    return limits.maxStreamMemory;
        default:                    return 0;
      }
    }

    bool fits( MemoryPool pool, size_t bytes ) const {
      return fits( used( pool ), bytes, limit( pool ) ) && fits( used(), bytes, limits.maxMemory );
    }

    // Take `bytes` from the pool and the total. False, taking nothing, when
    // either has too little left. Every success needs a matching release().
    bool reserve( MemoryPool pool, size_t bytes ) {
      if ( !fits( pool, bytes ) ) return false;
      pools->used[ (int) pool ] += bytes;
      return true;
    }

    void release( MemoryPool pool, size_t bytes ) { release( *pools, pool, bytes ); }
  };

  // Reserved memory that is given back when its owner goes away.
  class MemoryCharge {
    std::shared_ptr<MemoryBudget::Pools> pools;
    MemoryPool pool = MemoryPool::Work;
    size_t bytes = 0;

  public:
    MemoryCharge() {}
    // A copy holds nothing: the original still accounts for its own memory.
    MemoryCharge( const MemoryCharge & ) {}
    MemoryCharge & operator=( const MemoryCharge & ) { return *this; }
    ~MemoryCharge() { clear(); }

    size_t size() const { return bytes; }

    // Reserve `more` on top of what is held. False when it doesn't fit.
    bool add( MemoryBudget &from, MemoryPool _pool, size_t more ) {
      if ( pools && ( pools != from.pools || pool != _pool ) ) return false;
      if ( !from.reserve( _pool, more ) ) return false;
      pools = from.pools;
      pool = _pool;
      bytes += more;
      return true;
    }

    // Give part of it back.
    void giveBack( size_t less ) {
      if ( less > bytes ) less = bytes;
      if ( pools ) MemoryBudget::release( *pools, pool, less );
      bytes -= less;
    }

    void clear() {
      if ( pools ) MemoryBudget::release( *pools, pool, bytes );
      pools.reset();
      bytes = 0;
    }

    void swap( MemoryCharge &other ) {
      pools.swap( other.pools );
      std::swap( pool, other.pool );
      std::swap( bytes, other.bytes );
    }
  };
}
