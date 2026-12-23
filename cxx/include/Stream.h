#pragma once
#include "./Config.h"
#if GGGSX_ENABLE
#include <vector>
#include "./Types.h"
#include "./List.h"
#include "./Matrix.h"
#include "./Memory.h"
#include "./gen/Storage.h"

namespace ggg {

  // A gggsx stream (docs/gggsx.md; mirrors ts/gggsx/Stream.ts): a first-in,
  // first-out queue of values. It is a ring over a one-axis matrix of the
  // stream's storage, so values are clamped and quantized exactly as a G30
  // buffer of that storage would hold them. Every position the language sees
  // is relative to the head; the ring underneath is never visible.
  template <class T = DefaultTraits>
  class StreamT : public ListItem {
  public:
    using Number = typename T::Number;

    MatrixBaseT<T> *ring = nullptr;          // null when the capacity is 0
    const StorageDescriptor *storage = &StorageDescriptors[0];
    Index head = 0;
    Index available = 0;
    bool ended = false;
    // S30 J: the stream's rate in values per second, 0 when unset. Descriptive
    // metadata only: it never changes what a stream holds or how it moves.
    Number rate = Number( 0 );
    // E: the hex-list letter (0 for decimal) when given; otherwise the
    // storage's encoding applies.
    Char encoding = 0;
    bool hasEncoding = false;
    // Host binding (StreamCommands.h): the offered name this stream is bound
    // to, empty when unbound, and decimal-source text still waiting for a
    // delimiter.
    String binding;
    String pendingText;
    // What the ring, the stream and its name take from the stream pool.
    MemoryCharge charge;

    ~StreamT() { setRing( nullptr ); }

    void setRing( MatrixBaseT<T> *next ) {
      if ( ring ) { ring->release(); delete ring; }
      ring = next;
    }

    Index capacity() const { return ring ? ring->sizeScalar() : 0; }
    Index freeSpace() const { return ended ? 0 : capacity() - available; }

    // Empty the stream and clear `ended`.
    void reset() {
      head = 0;
      available = 0;
      ended = false;
      pendingText.clear();
    }

    // All or nothing: false, and nothing appended, when the values don't fit.
    bool push( const std::vector<Number> &values ) {
      if ( (Index) values.size() > freeSpace() ) return false;
      const Index cap = capacity();
      for ( const Number &value : values ) {
        ring->writeScalarFloat( value, ( head + available ) % cap );
        available++;
      }
      return true;
    }

    // The value `offset` places after the head (offset < available).
    Number at( Index offset ) const {
      return ring->readScalarFloat( ( head + offset ) % capacity(), 0 );
    }

    // How many values a read of up to `count` from `offset` would give.
    Index span( Index offset, Index count ) const {
      if ( offset < 0 ) offset = 0;
      if ( offset >= available ) return 0;
      Index n = available - offset;
      return ( count >= 0 && count < n ) ? count : n;
    }

    // Remove up to `count` values (all when negative) from the head.
    Index drain( Index count ) {
      Index n = ( count < 0 || count > available ) ? available : count;
      if ( capacity() ) head = ( head + n ) % capacity();
      available -= n;
      return n;
    }
  };

  using Stream = StreamT<>;

  // A source or sink the host offers, and the stream bound to it, if any.
  template <class T = DefaultTraits>
  struct StreamBindingT {
    String name;
    bool sink = false;
    StreamT<T> *stream = nullptr;
  };

} // namespace ggg
#endif
