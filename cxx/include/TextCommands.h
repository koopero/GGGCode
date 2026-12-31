#pragma once
#include "./Config.h"
#if GGGAX_ENABLE
#include "./Command.h"
#include "./Machine.h"
#include "./Matrix.h"
#include "./MatrixCommands.h"
#include "./Format.h"
#include "./gen/GXRuntimeEnums.h"

//
// gggax -- text commands (docs/gggax.md): A40 join, A41 split, A42 fit, A45 is,
// A46 which, A47 number, A48 length. Mirrors ts/gggax/gggaxCommands.ts.
//
// All seven work alike: V goes in, W is the buffer the answers go to, and P the
// first place there. Every answer is worked out before any is written, so W can
// also be read in V. A character is one Unicode code point.
//
namespace ggg {
  // Which side of its place A42 puts a text on (gggax.side).
  enum class TextSide : Int { Left = 0, Right = 1, Center = 2, None = -1, Unknown = -2 };

  inline TextSide textSideByIndex( Int index ) {
    return ggggxRuntimeEnumName( EnumGroupIndex::Side, index ) ? (TextSide) index : TextSide::Unknown;
  }
  inline TextSide textSideByName( const String &name ) {
    for ( Int i = 0; const char *side = ggggxRuntimeEnumName( EnumGroupIndex::Side, i ); i++ )
      if ( name == side ) return (TextSide) i;
    // A name that is a whole number is an index, as for every other enum in TS.
    const size_t digits = !name.empty() && name[0] == '-' ? 1 : 0;
    if ( digits == name.size() || name.find_first_not_of( "0123456789", digits ) != String::npos ) return TextSide::Unknown;
    return textSideByIndex( toInteger<Int>( std::strtod( name.c_str(), nullptr ) ) );
  }

  // Space, tab and line breaks: the only characters A41 splits at by itself.
  inline bool isTextSpace( char c ) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

  // `text` without those around it.
  inline String trimText( const String &text ) {
    size_t start = 0, end = text.size();
    while ( start < end && isTextSpace( text[start] ) ) start++;
    while ( end > start && isTextSpace( text[end - 1] ) ) end--;
    return text.substr( start, end - start );
  }

  // Go on `most` characters from byte `at`, or to the end of the text; `count`
  // is how many there were.
  inline size_t walkText( const String &text, size_t at, Index most, Index &count ) {
    unsigned point;
    for ( count = 0; count < most && at < text.size(); count++ ) at += readCharacter( text, at, point );
    return at;
  }

  // The shape all seven share: they collect the line's arguments, and at its end
  // answers() works out what to write.
  template <class T = DefaultTraits>
  class TextCommandT : public CommandTypeT<T> {
  protected:
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    // The letters that mean something of their own here.
    static constexpr Char Other = 'B', Decimals = 'D', From = 'X', Side = 'T', Otherwise = 'N';
    // The most decimals D gives, which is as many as fixed-point prints.
    static constexpr Index MaxDecimals = 16;
    // Every place there is, for a command that fills them all.
    static constexpr Index AllPlaces = 0x7fffffff;

    // A value of V or B. A number is also text: see toText().
    struct Item { Number number; String text; bool isNumber; };

    const bool givesText;            // the answers are text, which W must then hold
    MatrixBaseT<T> *target = nullptr;
    MatrixBaseT<T> *count = nullptr; // A41's H
    bool countGiven = false;
    std::vector<Index> offset;
    std::vector<Item> values, others;
    Index size = -1;                 // S; -1 when it isn't given
    Index from = 0;
    int decimals = -1;               // D; -1 when it isn't given
    TextSide side = TextSide::None;
    Number otherwise = Number( 0 );
    bool otherwiseGiven = false;

    // The answers, in one or the other.
    std::vector<String> texts;
    std::vector<Number> numbers;

    TextCommandT( const char *command, const char *description, bool text ) : givesText( text ) {
      name = command;
      describe( description );
      addArg( Target, text ? "buffer of text the answers go to (index or name)"
        : "buffer of numbers the answers go to (index or name)", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Offset, "first place there, as for G20 (default the start)", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      this->keeps = 2 * sizeof( Item );
    }

    // How many places the answers can take. With AllPlaces, those left over
    // become empty.
    virtual Index places() const { return (Index) values.size(); }
    // Work out the answers for the first `room` places. False when it has failed,
    // or the machine will say why it stopped.
    virtual bool answers( Index room ) = 0;

    // Pay for `bytes` of new text, which is held until the answers are written.
    bool pay( std::uint64_t bytes ) {
      const std::uint64_t most = 0x3fffffff;         // so that it fits any size_t
      if ( !machine->meter.spendText( (size_t) ( bytes < most ? bytes : most ) ) ) return false;
      if ( bytes >= most ) { machine->stopLine( TextFails::OutOfMemory ); return false; }
      return machine->hold( 2 * sizeof( String ) + (size_t) bytes );
    }

    bool answer( Number value ) {
      if ( !machine->hold( 2 * sizeof( Number ) ) ) return false;
      numbers.push_back( value );
      return true;
    }

    // Where text is wanted a number does too: as P13 prints it, or with D.
    void toText( std::vector<Item> &items, int digits = -1 ) {
      for ( Item &item : items ) if ( item.isNumber ) item.text = FormatNumber( item.number, digits );
    }

    // The text in B. The last one counts, as in any argument that takes one.
    const String * otherText() {
      if ( others.empty() ) return nullptr;
      toText( others, decimals );
      return &others.back().text;
    }

    // Every value as one text, with `between` going between them. Without one
    // they join as P13 prints them: only two numbers in a row get a comma.
    bool join( const String *between, String &out ) {
      toText( values, decimals );
      const auto comma = [&]( size_t i ) { return !between && i && values[i].isNumber && values[i - 1].isNumber; };
      std::uint64_t bytes = 0;
      for ( size_t i = 0; i < values.size(); i++ )
        bytes += values[i].text.size() + ( between && i ? between->size() : comma( i ) ? 1 : 0 );
      if ( !pay( bytes ) ) return false;
      out.reserve( (size_t) bytes );
      for ( size_t i = 0; i < values.size(); i++ ) {
        if ( between && i ) out += *between;
        else if ( comma( i ) ) out += (char) GGG::Comma;
        out += values[i].text;
      }
      return true;
    }

  public:
    void hookDone() override { freeAll( offset, values, others, texts, numbers ); }
    void hookCommand() override {
      target = count = nullptr;
      countGiven = otherwiseGiven = false;
      offset.clear(); values.clear(); others.clear(); texts.clear(); numbers.clear();
      size = decimals = -1;
      from = 0;
      side = TextSide::None;
      okay = 1;
    }

    void hookCode() override { if ( code == Offset ) offset.clear(); }

    void hookNumber() override {
      const auto atLeastZero = []( Index i ) { return i < 0 ? 0 : i; };
      switch ( code ) {
        case Target: target = machine->getRegister( refIndex( number ) ); break;
        case Status: count = machine->getRegister( refIndex( number ) ); countGiven = true; break;
        case Offset: offset.push_back( atLeastZero( argIndex( number ) ) ); break;
        case Value: values.push_back( { number, String(), true } ); break;
        case Other: others.push_back( { number, String(), true } ); break;
        case Size: size = atLeastZero( argIndex( number ) ); break;
        case From: from = atLeastZero( argIndex( number ) ); break;
        case Decimals: decimals = (int) std::min( MaxDecimals, atLeastZero( argIndex( number ) ) ); break;
        case Side: side = textSideByIndex( (Int) refIndex( number ) ); break;
        case Otherwise: otherwise = number; otherwiseGiven = true; break;
        default: break;
      }
    }

    void hookString() override {
      switch ( code ) {
        case Target: target = machine->resolveRegisterByName( string ); break;
        case Status: count = machine->resolveRegisterByName( string ); countGiven = true; break;
        case Value: values.push_back( { Number( 0 ), string, false } ); break;
        case Other: others.push_back( { Number( 0 ), string, false } ); break;
        case Side: side = textSideByName( string ); break;
        default: break;
      }
    }

    void hookFinish() override {
      const bool fills = places() == AllPlaces;      // A41, which also has an H
      if ( !target || ( fills && countGiven && !count ) ) {
        machine->outputFail( (Int) GGGFail::BufferNotFound );
        return;
      }
      if ( target->holdsText() != givesText ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "text and numbers don't convert" );
        return;
      }
      if ( fills && count && count->holdsText() ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "a buffer holds text" );
        return;
      }

      // Answers past the end of W are passed over, so they aren't worked out.
      const Index room = forEachCell( target, offset, places(), []( Index, Index ) {} );
      if ( !machine->work( room ) || !answers( room ) ) return;
      if ( givesText ) {
        if ( !matrixFillText( machine, target, offset, (Index) texts.size(), fills,
            [&]( Index i ) -> const String & { return texts[ (size_t) i ]; } ) ) return;
      } else {
        forEachCell( target, offset, (Index) numbers.size(),
          [&]( Index i, Index cell ) { target->writeScalarFloat( numbers[ (size_t) i ], cell ); } );
      }
      if ( fills && count && count->sizeScalar() > 0 ) count->writeScalarFloat( Number( (int) texts.size() ), 0 );
      machine->outputOK();
    }
  };

  // --- A40 join ----------------------------------------------------------------

  template <class T = DefaultTraits>
  class TextJoinT : public TextCommandT<T> {
    using Text = TextCommandT<T>;
    using Text::addArg; using Text::texts; using Text::otherText;
  public:
    TextJoinT() : Text( "A40", "Join many values into one text", true ) {
      addArg( Value, "texts and numbers to join, in order", "comma-list:data;one-or-more" );
      addArg( Text::Other, "text to put between every two; without it they join as P13 prints them", "", ArgumentKind::String );
      addArg( Text::Decimals, "decimals for each number (0 to 16); without it, as P13 prints it", "", ArgumentKind::Number );
    }

  protected:
    Index places() const override { return 1; }
    bool answers( Index room ) override {
      String joined;
      if ( !this->join( otherText(), joined ) ) return false;
      if ( room ) texts.push_back( std::move( joined ) );
      return true;
    }
  };

  // --- A41 split ---------------------------------------------------------------

  template <class T = DefaultTraits>
  class TextSplitT : public TextCommandT<T> {
    using Text = TextCommandT<T>;
    using Text::machine; using Text::addArg; using Text::texts;
    using Text::pay; using Text::otherText;

    // Where the piece of `text` that starts at `at` ends and the next one starts.
    // False for the last piece.
    static bool cut( const String &text, const String *separator, size_t at, size_t &end, size_t &next ) {
      if ( !separator ) {
        for ( end = at; end < text.size() && !isTextSpace( text[end] ); ) end++;
        for ( next = end; next < text.size() && isTextSpace( text[next] ); ) next++;
        return end < text.size();
      }
      if ( separator->empty() ) {
        Index one;
        next = end = walkText( text, at, 1, one );
        return end < text.size();
      }
      end = text.find( *separator, at );
      next = end + separator->size();
      return end != String::npos;
    }
  public:
    TextSplitT() : Text( "A41", "Split one text into many; the last place takes whatever is left", true ) {
      addArg( Value, "text to split; several values are joined first, as A40 does", "comma-list:data;one-or-more" );
      addArg( Text::Other, "text to split at, \"\" for single characters; without it, runs of spaces, tabs and line breaks", "", ArgumentKind::String );
      addArg( Status, "buffer whose first cell gets the number of pieces", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
    }

  protected:
    Index places() const override { return Text::AllPlaces; }
    bool answers( Index room ) override {
      const String *separator = otherText();
      String text;
      if ( !this->join( nullptr, text ) ) return false;

      // The most characters the search can look at.
      const std::int64_t bytes = (std::int64_t) text.size();
      const std::int64_t wanted = separator && !separator->empty() ? (std::int64_t) separator->size() : 1;
      if ( bytes >= wanted && !machine->work( ( bytes - wanted + 1 ) * wanted / 8 ) ) return false;

      if ( !separator ) text = trimText( text );
      // Only a separator leaves empty pieces.
      if ( !room || ( text.empty() && ( !separator || separator->empty() ) ) ) return true;
      for ( size_t at = 0, end, next;; at = next ) {
        const bool more = (Index) texts.size() < room - 1 && cut( text, separator, at, end, next );
        if ( !more ) end = text.size();
        if ( !pay( end - at ) ) return false;
        texts.push_back( text.substr( at, end - at ) );
        if ( !more ) return true;
      }
    }
  };

  // --- A42 fit -----------------------------------------------------------------

  template <class T = DefaultTraits>
  class TextFitT : public TextCommandT<T> {
    using Text = TextCommandT<T>;
    using Text::machine; using Text::addArg; using Text::values; using Text::texts;
    using Text::pay; using Text::toText; using Text::otherText;

    // So many characters of a repeated text: whole ones, then the bytes of a part.
    struct Padding { Index whole; size_t part; };

    static Padding padding( const String &filler, Index fillerCount, Index count ) {
      Index taken;
      return { count / fillerCount, walkText( filler, 0, count % fillerCount, taken ) };
    }
    static std::uint64_t bytesOf( const Padding &p, const String &filler ) {
      return (std::uint64_t) p.whole * filler.size() + p.part;
    }
    static void append( String &out, const Padding &p, const String &filler ) {
      for ( Index i = 0; i < p.whole; i++ ) out += filler;
      out.append( filler, 0, p.part );
    }
  public:
    TextFitT() : Text( "A42", "Cut or pad each text to a size", true ) {
      addArg( Value, "texts to fit", "comma-list:data;one-or-more" );
      addArg( Size, "characters to keep, and with T to pad to (default all)", "", ArgumentKind::Number );
      addArg( Text::From, "character to start from (default 0)", "", ArgumentKind::Number );
      addArg( Text::Side, "side the text sits on; without it, nothing is padded", "", ArgumentKind::Enum,
        (Int) EnumGroupIndex::Side );
      addArg( Text::Other, "text to pad with, repeated (default a space)", "", ArgumentKind::String );
      addArg( Text::Decimals, "decimals for each number (0 to 16); without it, as P13 prints it", "", ArgumentKind::Number );
    }

  protected:
    bool answers( Index room ) override {
      const TextSide side = this->side;
      if ( side == TextSide::Unknown ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "unknown side" );
        return false;
      }
      const String *other = otherText();
      const String filler = other ? *other : String( " " );
      Index fillerCount, skipped, kept;
      walkText( filler, 0, Text::AllPlaces, fillerCount );
      toText( values, this->decimals );
      for ( Index i = 0; i < room; i++ ) {
        const String &text = values[ (size_t) i ].text;
        if ( !machine->meter.spendText( text.size() ) ) return false;
        const size_t start = walkText( text, 0, this->from, skipped );
        const size_t end = walkText( text, start, this->size < 0 ? Text::AllPlaces : this->size, kept );
        const Index missing = side != TextSide::None && this->size >= 0 && fillerCount ? this->size - kept : 0;
        const Index before = side == TextSide::Right ? missing : side == TextSide::Center ? missing / 2 : 0;
        Padding left = { 0, 0 }, right = { 0, 0 };
        if ( missing ) {
          left = padding( filler, fillerCount, before );
          right = padding( filler, fillerCount, missing - before );
        }
        const std::uint64_t bytes = end - start + bytesOf( left, filler ) + bytesOf( right, filler );
        if ( !pay( bytes ) ) return false;
        String fitted;
        fitted.reserve( (size_t) bytes );
        append( fitted, left, filler );
        fitted.append( text, start, end - start );
        append( fitted, right, filler );
        texts.push_back( std::move( fitted ) );
      }
      return true;
    }
  };

  // --- A45 is, A46 which -------------------------------------------------------

  // Both look each text of V up in B.
  template <class T = DefaultTraits>
  class TextLookupT : public TextCommandT<T> {
    using Text = TextCommandT<T>;
    using Text::machine; using Text::values; using Text::others; using Text::toText;
  protected:
    using Number = typename T::Number;
    TextLookupT( const char *command, const char *description ) : Text( command, description, false ) {}

    // The answer for a text found at `place` in B, or -1 when it isn't there.
    virtual Number answerFor( Index place ) const = 0;

    bool answers( Index room ) override {
      toText( values );
      toText( others );
      for ( Index i = 0; i < room; i++ ) {
        const String &text = values[ (size_t) i ].text;
        Index place = -1;
        for ( size_t k = 0; k < others.size() && place < 0; k++ ) {
          const String &other = others[k].text;
          const bool same = other.size() == text.size();     // only then are characters compared
          if ( !machine->work( 1 + ( same ? (std::int64_t) ( text.size() >> 3 ) : 0 ) ) ) return false;
          if ( same && other == text ) place = (Index) k;
        }
        if ( !this->answer( answerFor( place ) ) ) return false;
      }
      return true;
    }
  };

  template <class T = DefaultTraits>
  class TextIsT : public TextLookupT<T> {
    using Text = TextCommandT<T>;
    using Number = typename T::Number;
  public:
    TextIsT() : TextLookupT<T>( "A45", "Tell whether each text is one of those in B: 1 or 0" ) {
      this->addArg( Value, "texts to look for", "comma-list:data;one-or-more" );
      this->addArg( Text::Other, "texts to compare with", "comma-list:data;one-or-more" );
    }
  protected:
    Number answerFor( Index place ) const override { return Number( place < 0 ? 0 : 1 ); }
  };

  template <class T = DefaultTraits>
  class TextWhichT : public TextLookupT<T> {
    using Text = TextCommandT<T>;
    using Number = typename T::Number;
  public:
    TextWhichT() : TextLookupT<T>( "A46", "Find each text in B: the place of the first that is the same" ) {
      this->addArg( Value, "texts to look for", "comma-list:data;one-or-more" );
      this->addArg( Text::Other, "texts to look in", "comma-list:data;one-or-more" );
      this->addArg( Text::Otherwise, "answer for a text that isn't there (default -1)", "", ArgumentKind::Number );
    }
  protected:
    Number answerFor( Index place ) const override {
      return place < 0 && this->otherwiseGiven ? this->otherwise : Number( (int) place );
    }
  };

  // --- A47 number --------------------------------------------------------------

  template <class T = DefaultTraits>
  class TextNumberT : public TextCommandT<T> {
    using Text = TextCommandT<T>;
    using Text::machine; using Text::addArg; using Text::values;
    using typename Text::Item;
    using Number = typename T::Number;
    using Ops = NumberOps<Number>;

    // Read a whole text that is a number, as A40 writes one. Names and hex lists
    // are left to the language itself: a typed "K" is a letter, not 1.
    static bool read( const String &given, Number &out ) {
      const String text = trimText( given );
      const size_t sign = !text.empty() && ( text[0] == '-' || text[0] == '+' ) ? 1 : 0;
      if ( text.compare( sign, String::npos, "\xE2\x88\x9E" ) == 0 ) {
        out = text[0] == '-' ? Number( 0 ) - Ops::infinity() : Ops::infinity();
        return true;
      }
      if ( !isDecimal( text, sign ) ) return false;
      out = Ops::parse( text.c_str(), nullptr );
      return true;
    }
  public:
    TextNumberT() : Text( "A47", "Read each text as a number", false ) {
      addArg( Value, "texts to read; spaces around the number are fine", "comma-list:data;one-or-more" );
      addArg( Text::Otherwise, "answer for a text that isn't a number (default ∅)", "", ArgumentKind::Number );
    }

  protected:
    bool answers( Index room ) override {
      // ∅, or 0 for a number type that has none.
      const Number none = this->otherwiseGiven ? this->otherwise : Ops::infinity() - Ops::infinity();
      for ( Index i = 0; i < room; i++ ) {
        const Item &item = values[ (size_t) i ];
        Number value = item.number;
        bool isNumber = value == value;
        if ( !item.isNumber ) {
          if ( !machine->meter.spendText( item.text.size() ) ) return false;
          isNumber = read( item.text, value );
        }
        if ( !this->answer( isNumber ? value : none ) ) return false;
      }
      return true;
    }
  };

  // --- A48 length --------------------------------------------------------------

  template <class T = DefaultTraits>
  class TextLengthT : public TextCommandT<T> {
    using Text = TextCommandT<T>;
    using Text::machine; using Text::addArg; using Text::values; using Text::toText;
    using Number = typename T::Number;
  public:
    TextLengthT() : Text( "A48", "Count the characters in each text", false ) {
      addArg( Value, "texts to measure", "comma-list:data;one-or-more" );
    }

  protected:
    bool answers( Index room ) override {
      toText( values );
      for ( Index i = 0; i < room; i++ ) {
        const String &text = values[ (size_t) i ].text;
        if ( !machine->meter.spendText( text.size() ) ) return false;
        Index count;
        walkText( text, 0, Text::AllPlaces, count );
        if ( !this->answer( Number( (int) count ) ) ) return false;
      }
      return true;
    }
  };

  using TextJoin = TextJoinT<>;
  using TextSplit = TextSplitT<>;
  using TextFit = TextFitT<>;
  using TextIs = TextIsT<>;
  using TextWhich = TextWhichT<>;
  using TextNumber = TextNumberT<>;
  using TextLength = TextLengthT<>;
}; // namespace ggg
#endif
