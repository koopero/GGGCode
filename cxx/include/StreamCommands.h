#pragma once
#include "./Config.h"
#if GGGSX_ENABLE
#include <cctype>
#include <cstdint>
#include <vector>
#include "./Machine.h"
#include "./Stream.h"
#include "./MatrixCommands.h"
#include "./Format.h"

namespace ggg {

  //
  // gggsx -- stream commands (docs/gggsx.md; mirrors ts/gggsx/gggsxCommands.ts).
  // Numbers follow the shared CommandConvention: S1 list, S8 describe, S10
  // read, S15 drain, S20 push, S25 peek, S30 open.
  //
  // Reading never consumes: S10 and S25 copy from the head and leave the
  // stream as it was, and only S15 removes values. S25 reports what it found
  // in a status buffer, so branching stays with T9/T21 and gggtx never sees a
  // stream.
  //

  // --- Host binding (mirrors ts/gggsx/StreamHost.ts) ------------------------
  //
  // A host offers named sources (it pushes data in) and sinks (it pulls data
  // out); a program binds a stream to one with S30 M. Pushes are all or
  // nothing, so a host can offer the same data again later. The machine's
  // onStreamBind and onStreamSink hooks tell the host when to start reading
  // its input and when there is output to take.

  template <class T>
  inline StreamBindingT<T> * findStreamBinding( MachineT<T> *machine, const String &name ) {
    for ( auto &b : machine->streamBindings ) if ( b.name == name ) return &b;
    return nullptr;
  }

  // Offer a source (sink = false) or sink by name. Offering again changes
  // its kind and keeps any stream bound to it.
  template <class T>
  inline void offerStream( MachineT<T> *machine, const String &name, bool sink ) {
    if ( StreamBindingT<T> *b = findStreamBinding( machine, name ) ) { b->sink = sink; return; }
    StreamBindingT<T> b;
    b.name = name;
    b.sink = sink;
    machine->streamBindings.push_back( b );
  }

  template <class T>
  inline StreamT<T> * boundStream( MachineT<T> *machine, const String &name ) {
    StreamBindingT<T> *b = findStreamBinding( machine, name );
    return b ? b->stream : nullptr;
  }

  // One stream per name: binding moves a stream off any name it had and
  // unbinds whatever stream had this name.
  template <class T>
  inline bool bindStream( MachineT<T> *machine, const String &name, StreamT<T> *stream ) {
    StreamBindingT<T> *binding = findStreamBinding( machine, name );
    if ( !binding ) return false;
    for ( auto &other : machine->streamBindings )
      if ( other.stream == stream && &other != binding ) other.stream = nullptr;
    if ( binding->stream && binding->stream != stream ) binding->stream->binding.clear();
    binding->stream = stream;
    stream->binding = name;
    stream->pendingText.clear();
    machine->onStreamBind( name, binding->sink );
    return true;
  }

  template <class T>
  inline void notifyStreamPush( MachineT<T> *machine, StreamT<T> *stream ) {
    if ( stream->binding.empty() ) return;
    StreamBindingT<T> *b = findStreamBinding( machine, stream->binding );
    if ( b && b->sink ) machine->onStreamSink( b->name );
  }

  // The hex-list letter a storage's own encoding gives, 0 for decimal.
  inline Char storageEncodingLetter( const StorageDescriptor *d ) {
    switch ( d ? d->encoding : 0 ) {
      case HexEncodings::HexNorm2: case HexEncodings::HexNorm1:
      case HexEncodings::HexList2: case HexEncodings::HexList1:
        return d->encoding;
      default: return 0;
    }
  }

  // How a stream's bytes are read and written: its E, else its storage's.
  template <class T>
  inline Char streamEncodingLetter( const StreamT<T> *stream ) {
    return stream->hasEncoding ? stream->encoding : storageEncodingLetter( stream->storage );
  }

  // One token of host text, read as a single value does in a V list (the
  // number forms of ParseData in ts/ggg/ParseData.ts): a decimal, a unitary
  // letter (Z K N, or π τ φ γ ∞ ∅), a 0X hex number, or a 0G/0H/0I/0J hex list;
  // each may be signed. Anything else -- including a decimal with trailing
  // text -- gives nothing.
  template <class N>
  inline void parseStreamToken( const String &token, std::vector<N> &values ) {
    size_t i = 0;
    const size_t n = token.size();
    bool negative = false;
    if ( i < n && ( token[i] == '+' || token[i] == '-' ) ) { negative = token[i] == '-'; i++; }
    if ( i >= n ) return;
    auto push = [&]( N value ) { values.push_back( negative ? N( 0 ) - value : value ); };
    const String rest = token.substr( i );

    // Unitary values.
    struct Unitary { const char *name; int which; };
    static const Unitary unitary[] = {
      { "Z", 0 }, { "z", 0 }, { "K", 1 }, { "k", 1 }, { "N", 2 }, { "n", 2 },
      { "\xCF\x80", 3 }, { "\xCF\x84", 4 }, { "\xCF\x86", 5 }, { "\xCE\xB3", 6 }, { "\xE2\x88\x9E", 7 },
      { "\xE2\x88\x85", 8 },
    };
    for ( const Unitary &u : unitary ) {
      if ( rest != u.name ) continue;
      switch ( u.which ) {
        case 0: push( N( 0 ) ); break;
        case 1: push( N( 1 ) ); break;
        case 2: push( N( -1 ) ); break;
        case 3: push( NumberOps<N>::pi() ); break;
        case 4: push( NumberOps<N>::tau() ); break;
        case 5: push( NumberOps<N>::phi() ); break;
        case 6: push( NumberOps<N>::gamma() ); break;
        case 7: push( NumberOps<N>::infinity() ); break;
        default: push( NumberOps<N>::infinity() - NumberOps<N>::infinity() ); break;
      }
      return;
    }

    auto hexDigit = []( char c ) -> int {
      if ( c >= '0' && c <= '9' ) return c - '0';
      if ( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
      if ( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
      return -1;
    };

    // Hex: 0X a whole number, 0G/0H/0I/0J a list (a trailing odd digit of a
    // two-digit list is dropped). Every digit must be hex.
    if ( rest.size() > 2 && rest[0] == '0' ) {
      const char letter = (char) std::toupper( (unsigned char) rest[1] );
      if ( letter == 'X' || letter == 'G' || letter == 'H' || letter == 'I' || letter == 'J' ) {
        for ( size_t k = 2; k < rest.size(); k++ ) if ( hexDigit( rest[k] ) < 0 ) return;
        if ( letter == 'X' ) {
          N value = N( 0 );
          for ( size_t k = 2; k < rest.size(); k++ ) value = value * N( 16 ) + N( hexDigit( rest[k] ) );
          push( value );
          return;
        }
        const size_t digits = letter == 'G' || letter == 'H' ? 2 : 1;
        const int div = letter == 'H' ? 255 : letter == 'J' ? 15 : 1;
        for ( size_t k = 2; k + digits <= rest.size(); k += digits ) {
          int value = hexDigit( rest[k] );
          if ( digits == 2 ) value = value * 16 + hexDigit( rest[k + 1] );
          push( div == 1 ? N( value ) : NumberOps<N>::ratio( value, div ) );
        }
        return;
      }
    }

    // Decimal: digits[.[digits]] or .digits, then an optional exponent.
    size_t k = 0;
    const size_t m = rest.size();
    auto digitsFrom = [&]( size_t at ) { size_t e = at; while ( e < m && rest[e] >= '0' && rest[e] <= '9' ) e++; return e; };
    size_t e = digitsFrom( 0 );
    if ( e > 0 ) {
      k = e;
      if ( k < m && rest[k] == '.' ) {
        k = digitsFrom( k + 1 );
      }
    } else {
      if ( m < 2 || rest[0] != '.' ) return;
      k = digitsFrom( 1 );
      if ( k == 1 ) return;
    }
    if ( k < m && ( rest[k] == 'e' || rest[k] == 'E' ) ) {
      size_t x = k + 1;
      if ( x < m && ( rest[x] == '+' || rest[x] == '-' ) ) x++;
      const size_t f = digitsFrom( x );
      if ( f == x ) return;
      k = f;
    }
    if ( k != m ) return;
    char *end = nullptr;
    push( NumberOps<N>::parse( rest.c_str(), &end ) );
  }

  // Decimal text: tokens separated by whitespace or commas. The last token
  // waits in pendingText until a delimiter (or the end) shows it is whole;
  // tokens that are not numbers are skipped. Bytes, not characters, are
  // scanned, so a UTF-8 sequence split across pushes simply waits with the
  // token it belongs to.
  template <class T>
  inline void decodeStreamText( const String &text, bool final, std::vector<typename T::Number> &values, String &pending ) {
    using Number = typename T::Number;
    auto delimiter = []( char c ) {
      return c == ',' || c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
    };
    size_t start = 0;
    const size_t n = text.size();
    for ( size_t i = 0; i <= n; i++ ) {
      if ( i < n && !delimiter( text[i] ) ) continue;
      if ( i == n && !final ) { pending = text.substr( start ); return; }
      if ( i > start ) parseStreamToken<Number>( text.substr( start, i - start ), values );
      start = i + 1;
    }
    pending.clear();
  }

  template <class T>
  inline void decodeStreamBytes( const StreamT<T> *stream, const uint8_t *data, size_t size, bool final,
      std::vector<typename T::Number> &values, String &pending ) {
    using Number = typename T::Number;
    const Char letter = streamEncodingLetter( stream );
    if ( !letter ) {
      decodeStreamText<T>( stream->pendingText + String( (const char *) data, size ), final, values, pending );
      return;
    }
    pending = stream->pendingText;
    for ( size_t i = 0; i < size; i++ ) {
      const int byte = data[i];
      switch ( letter ) {
        case HexEncodings::HexList2: values.push_back( Number( byte ) ); break;
        case HexEncodings::HexNorm2: values.push_back( NumberOps<Number>::ratio( byte, 255 ) ); break;
        case HexEncodings::HexList1:
          values.push_back( Number( byte >> 4 ) );
          values.push_back( Number( byte & 15 ) );
          break;
        case HexEncodings::HexNorm1:
          values.push_back( NumberOps<Number>::ratio( byte >> 4, 15 ) );
          values.push_back( NumberOps<Number>::ratio( byte & 15, 15 ) );
          break;
      }
    }
  }

  // Push host bytes into the stream bound to `name`, decoded by its encoding.
  // All or nothing: false, and nothing taken, when the stream is not bound or
  // the decoded values don't fit; offer the same bytes again later.
  template <class T>
  inline bool streamPush( MachineT<T> *machine, const String &name, const uint8_t *data, size_t size ) {
    StreamT<T> *stream = boundStream( machine, name );
    if ( !stream ) return false;
    std::vector<typename T::Number> values;
    String pending;
    decodeStreamBytes( stream, data, size, false, values, pending );
    if ( !stream->push( values ) ) return false;
    stream->pendingText = pending;
    return true;
  }

  // Text is always decimal, whatever the stream's encoding.
  template <class T>
  inline bool streamPushText( MachineT<T> *machine, const String &name, const String &text ) {
    StreamT<T> *stream = boundStream( machine, name );
    if ( !stream ) return false;
    std::vector<typename T::Number> values;
    String pending;
    decodeStreamText<T>( stream->pendingText + text, false, values, pending );
    if ( !stream->push( values ) ) return false;
    stream->pendingText = pending;
    return true;
  }

  template <class T>
  inline bool streamPushValues( MachineT<T> *machine, const String &name, const std::vector<typename T::Number> &values ) {
    StreamT<T> *stream = boundStream( machine, name );
    return stream && stream->push( values );
  }

  // The source has no more: what text was waiting is taken, then the stream
  // ends. False (and not ended) when that last text doesn't fit.
  template <class T>
  inline bool streamEnd( MachineT<T> *machine, const String &name ) {
    StreamT<T> *stream = boundStream( machine, name );
    if ( !stream ) return false;
    if ( stream->ended ) return true;
    std::vector<typename T::Number> values;
    String pending;
    decodeStreamText<T>( stream->pendingText, true, values, pending );
    if ( !stream->push( values ) ) return false;
    stream->pendingText.clear();
    stream->ended = true;
    return true;
  }

  template <class N>
  inline int quantizeStreamByte( N value, int div, int max ) {
    if ( !( value > N( 0 ) ) ) return 0;
    // At or past the top is tested before multiplying, so Q16.16 never
    // overflows: div is 1 for raw values and max for normalized ones.
    if ( value >= ( div == 1 ? N( max ) : N( 1 ) ) ) return max;
    const long q = stepFloor( value, div );
    return q < 0 ? 0 : q > max ? max : (int) q;
  }

  // Take up to `max` values (all when negative) from the head of the stream
  // bound to `name`, appended to `out` as bytes in its encoding: 0G/0H one byte
  // a value, 0I/0J two values a byte (an odd last value waits), decimal one
  // value a line.
  template <class T>
  inline size_t streamPull( MachineT<T> *machine, const String &name, std::vector<uint8_t> &out, long max = -1 ) {
    using Number = typename T::Number;
    StreamT<T> *stream = boundStream( machine, name );
    if ( !stream ) return 0;
    const Char letter = streamEncodingLetter( stream );
    const bool nibbles = letter == HexEncodings::HexList1 || letter == HexEncodings::HexNorm1;
    Index count = stream->available;
    if ( max >= 0 && (Index) max < count ) count = (Index) max;
    if ( nibbles ) count -= count % 2;
    const size_t before = out.size();
    for ( Index i = 0; i < count; i++ ) {
      const Number v = stream->at( i );
      switch ( letter ) {
        case HexEncodings::HexList2: out.push_back( (uint8_t) quantizeStreamByte( v, 1, 255 ) ); break;
        case HexEncodings::HexNorm2: out.push_back( (uint8_t) quantizeStreamByte( v, 255, 255 ) ); break;
        case HexEncodings::HexList1: case HexEncodings::HexNorm1: {
          const int div = letter == HexEncodings::HexNorm1 ? 15 : 1;
          const Number w = stream->at( ++i );
          out.push_back( (uint8_t) ( ( quantizeStreamByte( v, div, 15 ) << 4 ) | quantizeStreamByte( w, div, 15 ) ) );
          break;
        }
        default: {
          const String line = FormatNumber( v ) + "\n";
          out.insert( out.end(), line.begin(), line.end() );
        }
      }
    }
    stream->drain( count );
    return out.size() - before;
  }

  // --- Command plumbing --------------------------------------------------------

  // A stream or buffer reference as R/W/H give it: an index, or a name (a
  // numeric name falling back to an index).
  struct StreamRef {
    bool given = false;
    bool byName = false;
    Index index = -1;
    String name;
    void clear() { given = false; byName = false; index = -1; freeAll( name ); }
    void setIndex( Index i ) { given = true; byName = false; index = i; }
    void setName( const String &n ) { given = true; byName = true; name = n; }
  };

  template <class T>
  inline StreamT<T> * findStream( MachineT<T> *machine, const StreamRef &ref ) {
    if ( !ref.given ) return nullptr;
    return ref.byName ? machine->resolveStream( ref.name ) : machine->streams->getByIndex( ref.index );
  }

  template <class T>
  inline MatrixBaseT<T> * findStreamMatrix( MachineT<T> *machine, const StreamRef &ref ) {
    if ( !ref.given ) return nullptr;
    return ref.byName ? machine->resolveRegisterByName( ref.name ) : machine->getRegister( ref.index );
  }

  inline Index streamCount( Index value ) { return value < 0 ? 0 : value; }

  // What a stream takes from the stream pool: its ring, two objects (the stream
  // and the matrix under it) and its name. Mirrors streamMemory in
  // ts/gggsx/Stream.ts.
  template <typename Number>
  inline size_t streamBytes( const StorageDescriptor *storage, Index capacity, const String &name ) {
    return (size_t) capacity * storageScalarBytes<Number>( storage ) + 2 * MemoryPerObject + name.size();
  }

  // A new ring of `capacity` values in `storage`; nullptr for capacity 0.
  template <class T>
  inline MatrixBaseT<T> * newStreamRing( const StorageDescriptor *storage, Index capacity ) {
    if ( capacity <= 0 ) return nullptr;
    return newStoredMatrix<T>( storage, DimType{ capacity } );
  }

  // --- S30 open ----------------------------------------------------------------

  template <class T = DefaultTraits>
  class StreamOpenT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;

    StreamRef ref;
    String newName;
    bool hasNewName = false;
    Index capacity = 0;
    bool hasCapacity = false;
    const StorageDescriptor *storage = nullptr;
    bool badStorage = false;
    Char encoding = 0;
    bool hasEncoding = false;
    typename T::Number rate = typename T::Number( 0 );
    bool hasRate = false;
    String binding;
    bool hasBinding = false;
  public:
    StreamOpenT() {
      name = "S30";
      describe( "Open a stream: create it, or empty an existing one" );
      addArg( Register, "stream to reset (index or name)", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::StreamRegister );
      addArg( Alias, "name to give the stream", "", ArgumentKind::String );
      addArg( Size, "capacity in values (default and maximum: limits.maxStream)", "", ArgumentKind::Number );
      addArg( Storage, "storage type, as for G30", "", ArgumentKind::Enum, (Int) EnumGroupIndex::Storage );
      addArg( Encoding, "encoding for a host binding (default from the storage type)", "", ArgumentKind::Enum,
        (Int) EnumGroupIndex::Encoding );
      addArg( Rate, "rate in values per second for S8 to report (0: unset)", "", ArgumentKind::Number );
      addArg( Transform, "host source or sink to bind", "", ArgumentKind::String );
    }

    void hookDone() override { ref.clear(); freeAll( newName, binding ); }
    void hookCommand() override {
      ref.clear(); newName.clear(); hasNewName = false;
      capacity = 0; hasCapacity = false;
      storage = nullptr; badStorage = false;
      encoding = 0; hasEncoding = false;
      rate = typename T::Number( 0 ); hasRate = false;
      binding.clear(); hasBinding = false;
      okay = 1;
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: ref.setIndex( refIndex( number ) ); break;
        case Size: capacity = streamCount( argIndex( number ) ); hasCapacity = true; break;
        case Storage: storage = storageByIndex( toInteger<Index>( number ) ); badStorage = !storage; break;
        case Encoding:
          encoding = hexEncodingLetter( toInteger<Int>( number ) );
          hasEncoding = true;
          break;
        case Rate: rate = number > typename T::Number( 0 ) ? number : typename T::Number( 0 ); hasRate = true; break;
        default: break;
      }
    }

    void hookString() override {
      switch ( code ) {
        case Register: ref.setName( string ); break;
        case Alias: newName = string; hasNewName = true; break;
        case Storage: storage = storageByName( string ); badStorage = !storage; break;
        case Encoding: encoding = hexEncodingLetter( string ); hasEncoding = true; break;
        case Transform: binding = string; hasBinding = true; break;
        default: break;
      }
    }

    void hookFinish() override {
      const MachineLimits &limits = machine->limits;
      auto *list = machine->streams;

      // M binds to a source or sink the host offers.
      if ( hasBinding && !findStreamBinding( machine, binding ) ) {
        machine->outputFail( (Int) GGGFail::StreamNotFound, "no such host binding" );
        return;
      }
      if ( badStorage ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "unknown storage" );
        return;
      }

      // Select with R; with no R, by the name being assigned, so a bare
      // S30 L"s" run twice resets one stream rather than making two.
      StreamT<T> *stream = findStream( machine, ref );
      if ( !stream && ref.given && !hasNewName ) {
        machine->outputFail( (Int) GGGFail::StreamNotFound );
        return;
      }
      if ( !stream && hasNewName ) stream = list->getByName( newName );

      const bool sized = hasCapacity || !stream;
      const Index size = hasCapacity ? capacity : stream ? stream->capacity() : limits.maxStream;
      if ( limits.maxStream && sized && size > limits.maxStream ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "stream too large" );
        return;
      }

      if ( !stream && limits.maxRegisters && list->count() >= limits.maxRegisters ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "too many streams" );
        return;
      }

      // A new ring only when the capacity or storage is new.
      MatrixBaseT<T> *ring = nullptr;
      const StorageDescriptor *ringStorage = storage ? storage : stream ? stream->storage : &StorageDescriptors[0];
      const bool realloc = !stream || hasCapacity || storage;
      const String &finalName = hasNewName || !stream ? newName : stream->name;

      // Take the memory before making anything. A new ring has to fit beside
      // the old one; a rename takes only what the name grows by.
      MemoryCharge reserved;
      const size_t grows = !stream || finalName.size() <= stream->name.size() ? 0 : finalName.size() - stream->name.size();
      if ( !( realloc
        ? reserved.add( machine->memory, MemoryPool::Stream, streamBytes<typename T::Number>( ringStorage, size, finalName ) )
        : stream->charge.add( machine->memory, MemoryPool::Stream, grows ) ) ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "out of memory" );
        return;
      }
      if ( realloc && !machine->work( size ) ) return;
      if ( realloc && size > 0 ) {
        ring = newStreamRing<T>( ringStorage, size );
        if ( !ring ) {
          machine->outputFail( (Int) GGGFail::LimitExceeded, "stream too large" );
          return;
        }
      }

      if ( stream ) {
        if ( realloc ) { stream->setRing( ring ); stream->storage = ringStorage; stream->charge.swap( reserved ); }
        stream->reset();
        if ( hasNewName && stream->name != newName ) list->setItemName( stream, newName );
      } else {
        stream = new StreamT<T>();
        stream->setRing( ring );
        stream->storage = ringStorage;
        stream->charge.swap( reserved );
        stream->name = hasNewName ? newName : String();
        list->append( stream );
      }

      if ( hasEncoding ) { stream->encoding = encoding; stream->hasEncoding = true; }
      // A rate describes the stream, so it survives resets until a new J replaces it.
      if ( hasRate ) stream->rate = rate;
      if ( hasBinding ) bindStream( machine, binding, stream );
      machine->outputOK();
    }
  };
  using StreamOpen = StreamOpenT<>;

  // --- S20 push ----------------------------------------------------------------

  template <class T = DefaultTraits>
  class StreamPushT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    StreamRef ref;
    std::vector<Number> values;
    bool end = false;
  public:
    StreamPushT() {
      name = "S20";
      describe( "Push values onto the end of a stream; all or nothing" );
      addArg( Register, "stream (index or name)", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::StreamRegister );
      addArg( Value, "values to append, in order", "comma-list:number;one-or-more", ArgumentKind::Number );
      addArg( Repeat, "end the stream after these values", "", ArgumentKind::Number );
    }

    void hookDone() override { ref.clear(); freeAll( values ); }
    void hookCommand() override { ref.clear(); values.clear(); end = false; okay = 1; }

    // Keep a value until the line ends. Room for the list being doubled.
    bool keep( Number value ) {
      if ( !machine->hold( 2 * sizeof( Number ) ) ) return false;
      values.push_back( value );
      return true;
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: ref.setIndex( refIndex( number ) ); break;
        case Value: keep( number ); break;
        case Repeat: end = number != Number( 0 ); break;
        default: break;
      }
    }

    // A string in V pushes its characters' code points, as P10 prints them.
    void hookString() override {
      if ( code == Register ) { ref.setName( string ); return; }
      if ( code != Value ) return;
      const String &text = string;
      size_t i = 0;
      while ( i < text.size() ) {
        const uint8_t lead = (uint8_t) text[i];
        unsigned cp = lead;
        int extra = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
        size_t used = 1;
        if ( extra ) {
          unsigned acc = lead & ( extra == 3 ? 0x07 : extra == 2 ? 0x0F : 0x1F );
          bool valid = true;
          for ( int k = 1; k <= extra; k++ ) {
            if ( i + (size_t) k >= text.size() || ( (uint8_t) text[i + k] & 0xC0 ) != 0x80 ) { valid = false; break; }
            acc = ( acc << 6 ) | ( (uint8_t) text[i + k] & 0x3F );
          }
          if ( valid ) { cp = acc; used = (size_t) extra + 1; }
        }
        if ( !keep( Number( (int) cp ) ) ) return;
        i += used;
      }
    }

    void hookFinish() override {
      StreamT<T> *stream = findStream( machine, ref );
      if ( !stream ) { machine->outputFail( (Int) GGGFail::StreamNotFound ); return; }
      if ( !machine->work( (std::int64_t) values.size() ) ) return;
      if ( !stream->push( values ) ) { machine->outputFail( (Int) GGGFail::StreamOverflow ); return; }
      if ( end ) stream->ended = true;
      if ( !values.empty() ) notifyStreamPush( machine, stream );
      machine->outputOK();
    }
  };
  using StreamPush = StreamPushT<>;

  // --- S25 peek ----------------------------------------------------------------

  template <class T = DefaultTraits>
  class StreamPeekT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    StreamRef ref, window, status;
    Index offset = 0;
  public:
    StreamPeekT() {
      name = "S25";
      describe( "Copy the head of a stream into a buffer and write a status; never consumes" );
      addArg( Register, "stream (index or name)", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::StreamRegister );
      addArg( Target, "window buffer to fill (index or name)", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Status, "status buffer: ready, copied, ended (as many cells as it has)", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Offset, "offset from the head to start at", "", ArgumentKind::Number );
    }

    void hookDone() override { ref.clear(); window.clear(); status.clear(); }
    void hookCommand() override { ref.clear(); window.clear(); status.clear(); offset = 0; okay = 1; }

    void hookNumber() override {
      switch ( code ) {
        case Register: ref.setIndex( refIndex( number ) ); break;
        case Target: window.setIndex( refIndex( number ) ); break;
        case Status: status.setIndex( refIndex( number ) ); break;
        case Offset: offset = streamCount( argIndex( number ) ); break;
        default: break;
      }
    }

    void hookString() override {
      switch ( code ) {
        case Register: ref.setName( string ); break;
        case Target: window.setName( string ); break;
        case Status: status.setName( string ); break;
        default: break;
      }
    }

    void hookFinish() override {
      StreamT<T> *stream = findStream( machine, ref );
      if ( !stream ) { machine->outputFail( (Int) GGGFail::StreamNotFound ); return; }
      MatrixBaseT<T> *win = findStreamMatrix( machine, window );
      if ( !win ) { machine->outputFail( (Int) GGGFail::BufferNotFound ); return; }
      MatrixBaseT<T> *stat = findStreamMatrix( machine, status );
      if ( status.given && !stat ) { machine->outputFail( (Int) GGGFail::BufferNotFound ); return; }

      const Index size = win->sizeScalar();
      const Index copied = stream->span( offset, size );
      if ( !machine->work( copied ) ) return;
      for ( Index i = 0; i < copied; i++ ) win->writeScalarFloat( stream->at( offset + i ), i );
      if ( stat ) {
        // ready is computed here because the language has no comparisons.
        const Number report[3] = {
          Number( copied == size ? 1 : 0 ), Number( (int) copied ), Number( stream->ended ? 1 : 0 ),
        };
        const Index n = stat->sizeScalar() < 3 ? stat->sizeScalar() : 3;
        for ( Index i = 0; i < n; i++ ) stat->writeScalarFloat( report[i], i );
      }
      machine->outputOK();
    }
  };
  using StreamPeek = StreamPeekT<>;

  // --- S8 describe ----------------------------------------------------------------

  template <class T = DefaultTraits>
  class StreamDescribeT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    StreamRef ref, target;
  public:
    StreamDescribeT() {
      name = "S8";
      describe( "Write a stream's description into a buffer; never consumes" );
      addArg( Register, "stream (index or name)", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::StreamRegister );
      addArg( Target, "buffer to fill: available, capacity, ended, rate (as many cells as it has)", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
    }

    void hookDone() override { ref.clear(); target.clear(); }
    void hookCommand() override { ref.clear(); target.clear(); okay = 1; }

    void hookNumber() override {
      switch ( code ) {
        case Register: ref.setIndex( refIndex( number ) ); break;
        case Target: target.setIndex( refIndex( number ) ); break;
        default: break;
      }
    }

    void hookString() override {
      switch ( code ) {
        case Register: ref.setName( string ); break;
        case Target: target.setName( string ); break;
        default: break;
      }
    }

    void hookFinish() override {
      StreamT<T> *stream = findStream( machine, ref );
      if ( !stream ) { machine->outputFail( (Int) GGGFail::StreamNotFound ); return; }
      MatrixBaseT<T> *buf = findStreamMatrix( machine, target );
      if ( !buf ) { machine->outputFail( (Int) GGGFail::BufferNotFound ); return; }
      // ended is computed here because the language has no comparisons; the
      // rate is reported as S30 J declared it, 0 when unset.
      const Number report[4] = {
        Number( (int) stream->available ), Number( (int) stream->capacity() ),
        Number( stream->ended ? 1 : 0 ), stream->rate,
      };
      const Index n = buf->sizeScalar() < 4 ? buf->sizeScalar() : 4;
      for ( Index i = 0; i < n; i++ ) buf->writeScalarFloat( report[i], i );
      machine->outputOK();
    }
  };
  using StreamDescribe = StreamDescribeT<>;

  // --- S15 drain ---------------------------------------------------------------

  template <class T = DefaultTraits>
  class StreamDrainT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;

    StreamRef ref;
    Index count = -1;
  public:
    StreamDrainT() {
      name = "S15";
      describe( "Remove values from the head of a stream" );
      addArg( Register, "stream (index or name)", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::StreamRegister );
      addArg( Size, "how many values to remove (default all)", "", ArgumentKind::Number );
    }

    void hookDone() override { ref.clear(); }
    void hookCommand() override { ref.clear(); count = -1; okay = 1; }

    void hookNumber() override {
      if ( code == Register ) ref.setIndex( refIndex( number ) );
      else if ( code == Size ) count = streamCount( argIndex( number ) );
    }

    void hookString() override {
      if ( code == Register ) ref.setName( string );
    }

    void hookFinish() override {
      StreamT<T> *stream = findStream( machine, ref );
      if ( !stream ) { machine->outputFail( (Int) GGGFail::StreamNotFound ); return; }
      stream->drain( count );
      machine->outputOK();
    }
  };
  using StreamDrain = StreamDrainT<>;

  // --- S10 read ----------------------------------------------------------------

  template <class T = DefaultTraits>
  class StreamReadT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg; using Base::addResponse;

    StreamRef ref;
    Index offset = 0;
    Index count = -1;
    Char encoding = 0;
    bool hasEncoding = false;
  public:
    StreamReadT() {
      name = "S10";
      describe( "Read a stream back as a replayable S20 push; never consumes" );
      addArg( Register, "stream (index or name)", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::StreamRegister );
      addArg( Offset, "offset from the head", "", ArgumentKind::Number );
      addArg( Size, "how many values (default the rest)", "", ArgumentKind::Number );
      addArg( Encoding, "output encoding, as for G10", "", ArgumentKind::Enum, (Int) EnumGroupIndex::Encoding );
      addResponse( "S20", "Replayable stream push." );
      addResponse( "OK", "Stream read successfully." );
    }

    void hookDone() override { ref.clear(); }
    void hookCommand() override { ref.clear(); offset = 0; count = -1; encoding = 0; hasEncoding = false; okay = 1; }

    void hookNumber() override {
      switch ( code ) {
        case Register: ref.setIndex( refIndex( number ) ); break;
        case Offset: offset = streamCount( argIndex( number ) ); break;
        case Size: count = streamCount( argIndex( number ) ); break;
        case Encoding:
          encoding = hexEncodingLetter( toInteger<Int>( number ) );
          hasEncoding = true;
          break;
        default: break;
      }
    }

    void hookString() override {
      if ( code == Register ) ref.setName( string );
      else if ( code == Encoding ) { encoding = hexEncodingLetter( string ); hasEncoding = true; }
    }

    void hookFinish() override {
      StreamT<T> *stream = findStream( machine, ref );
      if ( !stream ) { machine->outputFail( (Int) GGGFail::StreamNotFound ); return; }
      const Index n = stream->span( offset, count );
      if ( !machine->work( n ) ) return;
      if ( n ) {
        const Char letter = hasEncoding ? encoding : storageEncodingLetter( stream->storage );
        String line( "S20 " );
        line += (Char) Register;
        line += std::to_string( (long) stream->index );
        line += (Char) EndArgument;
        line += (Char) Value;
        if ( letter ) {
          line += '0';
          line += letter;
          for ( Index i = 0; i < n; i++ ) appendHexListItem( line, stream->at( offset + i ), letter );
        } else {
          for ( Index i = 0; i < n; i++ ) {
            if ( i ) line += (Char) Comma;
            line += FormatNumber( stream->at( offset + i ) );
          }
        }
        line += (Char) End;
        machine->output( line );
      }
      machine->outputOK();
    }
  };
  using StreamRead = StreamReadT<>;

  // --- S1 list -----------------------------------------------------------------

  template <class T = DefaultTraits>
  class StreamListT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::okay; using Base::name;
    using Base::describe; using Base::addResponse;
  public:
    StreamListT() {
      name = "S1";
      describe( "List streams" );
      addResponse( "S-1", "Stream list header; one comment line per stream follows." );
      addResponse( "OK", "Streams listed successfully." );
    }

    void hookCommand() override { okay = 1; }

    void hookFinish() override {
      machine->output( String( "S-1; List streams" ) );
      machine->output( (Char) End );
      for ( Index i = 0; i < machine->streams->count(); i++ ) {
        StreamT<T> *s = machine->streams->getByIndex( i );
        String line( "; " );
        line += std::to_string( (long) s->index );
        if ( !s->name.empty() ) { line += '|'; line += FormatString( s->name ); }
        line += ": ";
        line += std::to_string( (long) s->available );
        line += '/';
        line += std::to_string( (long) s->capacity() );
        if ( s->ended ) line += " ended";
        line += (Char) End;
        machine->output( line );
      }
      machine->outputOK();
    }
  };
  using StreamList = StreamListT<>;

} // namespace ggg
#endif
