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
  //
  // A stream of Text storage holds a text in each place instead of a number.
  template <class T = DefaultTraits>
  class StreamT : public ListItem {
  public:
    using Number = typename T::Number;

    MatrixBaseT<T> *ring = nullptr;          // null when the capacity is 0
    const StorageDescriptor *storage = &StorageDescriptors[0];
    Index longest = 0;                       // of Text( longest ), else 0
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
    // What the ring, its texts, the stream and its name take from the stream pool.
    MemoryCharge charge;

    ~StreamT() { setRing( nullptr ); }

    void setRing( MatrixBaseT<T> *next ) {
      if ( ring ) { ring->release(); delete ring; }
      ring = next;
    }

    Index capacity() const { return ring ? ring->sizeScalar() : 0; }
    Index freeSpace() const { return ended ? 0 : capacity() - available; }

    // Its values are text: pushText and textAt reach them, and push does nothing.
    bool holdsText() const { return storage->text; }

    // Why a text can't go in a stream of text, or nullptr.
    const char * refusal( const String &text ) const {
      return longest && text.size() > (size_t) longest ? TextFails::TooLong : nullptr;
    }

    // Empty `count` texts from the head, and give back the memory they took.
    void forget( Index count ) {
      if ( !ring || !holdsText() ) return;
      const size_t held = ring->textBytes();
      for ( Index i = 0; i < count; i++ ) ring->writeText( String(), ( head + i ) % capacity() );
      charge.giveBack( held - ring->textBytes() );
    }

    // Empty the stream and clear `ended`.
    void reset() {
      forget( available );
      head = 0;
      available = 0;
      ended = false;
      pendingText.clear();
    }

    // All or nothing: false, and nothing appended, when the values don't fit.
    bool push( const std::vector<Number> &values ) {
      if ( (Index) values.size() > freeSpace() || holdsText() ) return false;
      for ( const Number &value : values ) append( value );
      return true;
    }

    // One value, once freeSpace() has been checked.
    void append( Number value ) {
      ring->writeScalarFloat( value, ( head + available ) % capacity() );
      available++;
    }

    // As push, for a stream of text: every one has passed refusal(). Their memory
    // is reserved first; answers TextFails::OutOfMemory when there is none.
    const char * pushText( MemoryBudget &memory, const std::vector<String> &texts, bool &pushed ) {
      pushed = false;
      if ( (Index) texts.size() > freeSpace() || !holdsText() ) return nullptr;
      size_t bytes = 0;
      for ( const String &text : texts ) bytes += text.size();
      if ( !charge.add( memory, MemoryPool::Stream, bytes ) ) return TextFails::OutOfMemory;
      for ( const String &text : texts ) {
        ring->writeText( text, ( head + available ) % capacity() );
        available++;
      }
      pushed = true;
      return nullptr;
    }

    // The value `offset` places after the head (offset < available).
    Number at( Index offset ) const {
      return ring->readScalarFloat( ( head + offset ) % capacity(), 0 );
    }

    // The same for a stream of text.
    const String & textAt( Index offset ) const {
      return *ring->readText( ( head + offset ) % capacity() );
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
      forget( n );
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
