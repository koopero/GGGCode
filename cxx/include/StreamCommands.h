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

    if ( !isDecimal( rest ) ) return;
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

  // Host text for a stream of text: a text for each line, with its LF or CRLF
  // taken off. A line cut off at the end waits in pendingText, unless `final`. A
  // line too long for the stream, or without a limit of its own for
  // limits.maxLineLength, is skipped, as a token that is no number is.
  template <class T>
  inline void decodeStreamLines( const MachineT<T> *machine, const StreamT<T> *stream, const String &text, bool final,
      std::vector<String> &texts, String &pending ) {
    const Index limit = stream->longest ? stream->longest : machine->limits.maxLineLength;
    const size_t longest = limit > 0 ? (size_t) limit : String::npos - 2;
    const auto take = [&]( size_t start, size_t end ) {
      if ( end > start && text[end - 1] == '\r' ) end--;
      if ( end - start <= longest ) texts.push_back( text.substr( start, end - start ) );
    };
    size_t start = 0;
    for ( size_t end; ( end = text.find( '\n', start ) ) != String::npos; start = end + 1 ) take( start, end );
    pending.clear();
    if ( !final ) pending = text.substr( start, longest + 2 );   // no more than shows that it is too long
    else if ( start < text.size() ) take( start, text.size() );
  }

  // Put lines from a host in a stream of text, all or nothing.
  template <class T>
  inline bool takeStreamLines( MachineT<T> *machine, StreamT<T> *stream, const String &text, bool final ) {
    std::vector<String> texts;
    String pending;
    decodeStreamLines( machine, stream, stream->pendingText + text, final, texts, pending );
    bool pushed = false;
    stream->pushText( machine->memory, texts, pushed );
    if ( pushed ) stream->pendingText = pending;
    return pushed;
  }

  // Push host bytes into the stream bound to `name`, decoded by its encoding; a
  // stream of text takes them as lines. All or nothing: false, and nothing taken,
  // when the stream is not bound or the decoded values don't fit; offer the same
  // bytes again later.
  template <class T>
  inline bool streamPush( MachineT<T> *machine, const String &name, const uint8_t *data, size_t size ) {
    StreamT<T> *stream = boundStream( machine, name );
    if ( !stream ) return false;
    if ( stream->holdsText() ) return takeStreamLines( machine, stream, String( (const char *) data, size ), false );
    std::vector<typename T::Number> values;
    String pending;
    decodeStreamBytes( stream, data, size, false, values, pending );
    if ( !stream->push( values ) ) return false;
    stream->pendingText = pending;
    return true;
  }

  // Text is always decimal, whatever the stream's encoding, or lines for a stream
  // of text.
  template <class T>
  inline bool streamPushText( MachineT<T> *machine, const String &name, const String &text ) {
    StreamT<T> *stream = boundStream( machine, name );
    if ( !stream ) return false;
    if ( stream->holdsText() ) return takeStreamLines( machine, stream, text, false );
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

  #if GGGAX_ENABLE
  // Texts as they are, for a stream of text. False when one is too long for it.
  template <class T>
  inline bool streamPushTexts( MachineT<T> *machine, const String &name, const std::vector<String> &texts ) {
    StreamT<T> *stream = boundStream( machine, name );
    if ( !stream ) return false;
    for ( const String &text : texts ) if ( stream->refusal( text ) ) return false;
    bool pushed = false;
    stream->pushText( machine->memory, texts, pushed );
    return pushed;
  }
  #endif

  // The source has no more: what text was waiting is taken, then the stream
  // ends. False (and not ended) when that last text doesn't fit.
  template <class T>
  inline bool streamEnd( MachineT<T> *machine, const String &name ) {
    StreamT<T> *stream = boundStream( machine, name );
    if ( !stream ) return false;
    if ( stream->ended ) return true;
    if ( stream->holdsText() ) {
      if ( !takeStreamLines( machine, stream, String(), true ) ) return false;
      stream->ended = true;
      return true;
    }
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
  // value a line. A stream of text gives a line for each.
  template <class T>
  inline size_t streamPull( MachineT<T> *machine, const String &name, std::vector<uint8_t> &out, long max = -1 ) {
    using Number = typename T::Number;
    StreamT<T> *stream = boundStream( machine, name );
    if ( !stream ) return 0;
    if ( stream->holdsText() ) {
      const size_t before = out.size();
      const Index count = stream->span( 0, max < 0 ? -1 : (Index) max );
      for ( Index i = 0; i < count; i++ ) {
        const String &text = stream->textAt( i );
        out.insert( out.end(), text.begin(), text.end() );
        out.push_back( '\n' );
      }
      stream->drain( count );
      return out.size() - before;
    }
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
  inline MatrixBaseT<T> * newStreamRing( const StorageDescriptor *storage, Index capacity, Index longest ) {
    if ( capacity <= 0 ) return nullptr;
    return newStoredMatrix<T>( storage, DimType{ capacity }, longest );
  }

  // The work in moving a text: a unit, and one for every 8 bytes.
  inline std::int64_t streamTextWork( const String &text ) { return 1 + (std::int64_t) ( text.size() >> 3 ); }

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
    Index longest = 0;               // with storage: of Text( longest ), else 0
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
      storage = nullptr; longest = 0; badStorage = false;
      encoding = 0; hasEncoding = false;
      rate = typename T::Number( 0 ); hasRate = false;
      binding.clear(); hasBinding = false;
      okay = 1;
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: ref.setIndex( refIndex( number ) ); break;
        case Size: capacity = streamCount( argIndex( number ) ); hasCapacity = true; break;
        case Storage: storage = storageByIndex( toInteger<Index>( number ) ); longest = 0; badStorage = !storage; break;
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
        case Storage: storage = storageByName( string, longest ); badStorage = !storage; break;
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
      const Index ringLongest = storage ? longest : stream ? stream->longest : 0;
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
        ring = newStreamRing<T>( ringStorage, size, ringLongest );
        if ( !ring ) {
          machine->outputFail( (Int) GGGFail::LimitExceeded, "stream too large" );
          return;
        }
      }

      if ( stream ) {
        stream->reset();
        if ( realloc ) {
          stream->setRing( ring );
          stream->storage = ringStorage;
          stream->longest = ringLongest;
          stream->charge.swap( reserved );
        }
        if ( hasNewName && stream->name != newName ) list->setItemName( stream, newName );
      } else {
        stream = new StreamT<T>();
        stream->setRing( ring );
        stream->storage = ringStorage;
        stream->longest = ringLongest;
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

    // A text in V, and how many numbers came before it.
    struct TextAt { size_t at; String text; };

    StreamRef ref;
    std::vector<Number> values;
    std::vector<TextAt> texts;
    bool end = false;
  public:
    StreamPushT() {
      name = "S20";
      describe( "Push values onto the end of a stream; all or nothing" );
      addArg( Register, "stream (index or name)", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::StreamRegister );
      addArg( Value, "values to append, in order; texts for a stream of text", "comma-list:data;one-or-more" );
      addArg( Repeat, "end the stream after these values", "", ArgumentKind::Number );
    }

    void hookDone() override { ref.clear(); freeAll( values, texts ); }
    void hookCommand() override { ref.clear(); values.clear(); texts.clear(); end = false; okay = 1; }

    // Values are kept until the line ends. Room for the list being doubled.
    void hookNumber() override {
      switch ( code ) {
        case Register: ref.setIndex( refIndex( number ) ); break;
        case Value: if ( machine->hold( 2 * sizeof( Number ) ) ) values.push_back( number ); break;
        case Repeat: end = number != Number( 0 ); break;
        default: break;
      }
    }

    void hookString() override {
      if ( code == Register ) ref.setName( string );
      else if ( code == Value && machine->hold( 2 * sizeof( TextAt ) + string.size() ) )
        texts.push_back( { values.size(), string } );
    }

    // Give every character of a text as its code point, as P10 prints them.
    template <class F>
    static void codePoints( const String &text, F &&give ) {
      for ( size_t i = 0; i < text.size(); ) {
        unsigned point;
        i += readCharacter( text, i, point );
        give( Number( (int) point ) );
      }
    }

    // For a stream of text every value is a text it can hold.
    bool pushToText( StreamT<T> *stream ) {
      std::int64_t units = 0;
      std::vector<String> all;
      all.reserve( texts.size() );
      for ( TextAt &item : texts ) {
        const char *why = item.at ? TextFails::NotText : stream->refusal( item.text );
        if ( why ) { machine->failText( why ); return false; }
        units += streamTextWork( item.text );
        all.emplace_back();
        all.back().swap( item.text );
      }
      if ( !values.empty() ) { machine->failText( TextFails::NotText ); return false; }
      if ( !machine->work( units ) ) return false;
      bool pushed = false;
      const char *why = stream->pushText( machine->memory, all, pushed );
      if ( why ) machine->failText( why );
      else if ( !pushed ) machine->outputFail( (Int) GGGFail::StreamOverflow );
      return pushed;
    }

    // For one of numbers a text is its characters' code points.
    bool pushToNumbers( StreamT<T> *stream ) {
      std::int64_t count = (std::int64_t) values.size();
      for ( const TextAt &item : texts ) codePoints( item.text, [&]( Number ) { count++; } );
      if ( !machine->work( count ) ) return false;
      if ( count > (std::int64_t) stream->freeSpace() ) {
        machine->outputFail( (Int) GGGFail::StreamOverflow );
        return false;
      }
      size_t next = 0;
      for ( const TextAt &item : texts ) {
        while ( next < item.at ) stream->append( values[next++] );
        codePoints( item.text, [&]( Number value ) { stream->append( value ); } );
      }
      while ( next < values.size() ) stream->append( values[next++] );
      return true;
    }

    void hookFinish() override {
      StreamT<T> *stream = findStream( machine, ref );
      if ( !stream ) { machine->outputFail( (Int) GGGFail::StreamNotFound ); return; }
      const Index held = stream->available;
      if ( !( stream->holdsText() ? pushToText( stream ) : pushToNumbers( stream ) ) ) return;
      if ( end ) stream->ended = true;
      if ( stream->available > held ) notifyStreamPush( machine, stream );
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
      if ( stat && stat->holdsText() ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "a buffer holds text" );
        return;
      }
      if ( win->holdsText() != stream->holdsText() ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "text and numbers don't convert" );
        return;
      }

      const Index size = win->sizeScalar();
      const Index copied = stream->span( offset, size );
      if ( stream->holdsText() ) {
        if ( !matrixFillText( machine, win, {}, copied, false,
            [&]( Index i ) -> const String & { return stream->textAt( offset + i ); } ) ) return;
      } else {
        if ( !machine->work( copied ) ) return;
        for ( Index i = 0; i < copied; i++ ) win->writeScalarFloat( stream->at( offset + i ), i );
      }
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
      if ( buf->holdsText() ) { machine->outputFail( (Int) GGGFail::LimitExceeded, "a buffer holds text" ); return; }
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

    // `S20 R# V"..."` lines: always quoted, whatever E asks for, and split so
    // that a line can replay.
    void outputTexts( const StreamT<T> *stream, Index n ) {
      std::int64_t units = 0;
      for ( Index i = 0; i < n; i++ ) units += streamTextWork( stream->textAt( offset + i ) );
      if ( !machine->work( units ) ) return;
      for ( Index at = 0; at < n; ) {
        String line( "S20 " );
        line += (Char) Register;
        line += std::to_string( (long) stream->index );
        line += (Char) EndArgument;
        line += (Char) Value;
        size_t bytes = 0;
        for ( const Index start = at; at < n; at++ ) {
          const String &text = stream->textAt( offset + at );
          bytes += text.size();
          if ( at > start ) {
            if ( bytes > ReplayLineText ) break;
            line += (Char) Comma;
          }
          line += FormatString( text );
        }
        line += (Char) End;
        machine->output( line );
      }
      machine->outputOK();
    }

    void hookFinish() override {
      StreamT<T> *stream = findStream( machine, ref );
      if ( !stream ) { machine->outputFail( (Int) GGGFail::StreamNotFound ); return; }
      const Index n = stream->span( offset, count );
      if ( stream->holdsText() ) { outputTexts( stream, n ); return; }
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
