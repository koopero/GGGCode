#pragma once
#include "./Config.h"
#if GGGPX_ENABLE
#include "./Command.h"
#include "./Format.h"

namespace ggg {
  // Mirrors the TS gggpx PrintNumbers hooks (ts/gggpx/PrintCommands.ts) so both
  // implementations emit identical output: the code letter is written once per
  // argument (a space separates arguments), values are comma-separated, and the
  // line is terminated with End + OK. No response-command prefix is emitted.
  template <class T = DefaultTraits>
  class PrintNumbersT : virtual public CommandTypeT<T> {
  public:
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Number = typename T::Number;

    bool needSeperator = false;
    bool wroteCode = false;
    bool firstValue = true;
    Char encoding = 0;               // hex-list letter from E; 0 = decimal
    bool firstEncoding = false;      // the next value is the first of an E
    bool printEncoding = false;      // ...which began with -1: print it

    PrintNumbersT() {
      name = PrintNumbersName;
      #if GGGGX_ENABLE
      const Int domain = (Int) EnumGroupIndex::Encoding;
      #else
      const Int domain = -1;
      #endif
      this->describe( "Print args as numbers." );
      this->addArg( Encoding, "encoding for the arguments after it (index or name); default decimal. E-1,... prints E itself", "",
        ArgumentKind::Enum, domain );
    }

    void hookCommand() override {
      needSeperator = false;
      encoding = 0;
      okay = 1;
    }

    void hookCode() override {
      firstValue = true;
      wroteCode = false;
      firstEncoding = code == Encoding;
      printEncoding = false;
    }

    // True when the value belonged to E, rather than being one to print.
    bool takeEncoding( bool isString ) {
      if ( code != Encoding || printEncoding ) return false;
      const bool first = firstEncoding;
      firstEncoding = false;
      if ( isString ) encoding = hexEncodingLetter( string );
      else if ( first && number == Number( -1 ) ) printEncoding = true;
      else encoding = hexEncodingLetter( toInteger<Int>( number ) );
      return true;
    }

    void writeCode() {
      if ( wroteCode ) return;
      if ( needSeperator ) machine->output( GGG::EndArgument );
      machine->output( code );
      wroteCode = true;
      needSeperator = true;
    }

    void printNumber() {
      writeCode();
      if ( encoding ) {
        // One list per argument: its prefix once, then digits with no commas.
        String digits;
        if ( firstValue ) { digits += '0'; digits += encoding; }
        appendHexListItem( digits, number, encoding );
        machine->output( digits );
      } else {
        if ( !firstValue ) machine->output( GGG::Comma );
        machine->output( FormatNumber( number ) );
      }
      firstValue = false;
    }

    void hookNumber() override {
      if ( !takeEncoding( false ) ) printNumber();
    }

    // Mirrors the TS reference (ts/gggpx/PrintCommands.ts PrintNumbersHookValue):
    // a string argument prints as the code point of each of its characters under
    // the current arg code -- "abc" is V97,98,99 -- and the arg code prints once
    // per argument even when the string carries no characters ("V\"\"" is V).
    // Quoted strings reach the command as raw UTF-8 bytes (Machine.h decodes
    // UTF-8 only outside quotes), so the decoding happens here. A byte that
    // cannot start a valid sequence prints as itself instead of voiding the
    // rest of the string.
    void hookString() override {
      if ( takeEncoding( true ) ) return;
      writeCode();

      const String &text = string;
      size_t i = 0;
      while ( i < text.size() ) {
        uint8_t lead = (uint8_t) text[i];
        unsigned cp;
        int extra = 0;
        if ( lead >= 0xF0 ) { cp = lead & 0x07; extra = 3; }
        else if ( lead >= 0xE0 ) { cp = lead & 0x0F; extra = 2; }
        else if ( lead >= 0xC0 ) { cp = lead & 0x1F; extra = 1; }
        else { cp = lead; }  // ASCII, or a stray continuation byte

        size_t used = 1;  // ASCII, or a malformed lead: the byte alone
        if ( extra > 0 ) {
          unsigned acc = cp;
          bool valid = true;
          for ( int k = 1; k <= extra; k++ ) {
            if ( i + (size_t) k >= text.size() || ( (uint8_t) text[i + k] & 0xC0 ) != 0x80 ) {
              valid = false;
              break;
            }
            acc = (acc << 6) | ( (uint8_t) text[i + k] & 0x3F );
          }
          if ( valid ) {
            cp = acc;
            used = (size_t) extra + 1;
          }
        }

        number = (Number) cp;
        printNumber();
        i += used;
      }
    }

    void hookFinish() override {
      machine->output( End );
      machine->outputOK();
    }
  };
  using PrintNumbers = PrintNumbersT<>;

  template <class T = DefaultTraits>
  class PrintStringT : virtual public CommandTypeT<T> {
  protected:
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Number = typename T::Number;

    // A line break would end the comment, and the rest would read as output of
    // its own: a forged OK. It prints as a space.
    static Char inComment( Char c ) { return c == '\n' || c == '\r' ? ' ' : c; }

  public:
    PrintStringT() {
      name = PrintStringName;
    }

    void hookCommand() override {
      machine->output( Comment );
    }
    void hookString() override {
      String text = string;
      for ( Char &c : text ) c = inComment( c );
      machine->output( text );
    }


    void hookNumber() override {
      // A number that is no code point prints as U+FFFD, the replacement character.
      const long point = toInteger<long>( NumberOps<Number>::floor( number ) );
      const bool valid = number == number && point >= 0 && point <= 0x10FFFF
        && !( point >= 0xD800 && point <= 0xDFFF );
      unsigned int codepoint = valid ? (unsigned int) point : 0xFFFD;
      if (codepoint <= 0x7F) {
          // Single byte (ASCII)
          machine->output( inComment( (Char) codepoint ) );
      } else if (codepoint <= 0x07FF) {
          // Two bytes
          machine->output(static_cast<uint8_t>(0xC0 | ((codepoint >> 6) & 0x1F)));
          machine->output(static_cast<uint8_t>(0x80 | (codepoint & 0x3F)));
      } else if (codepoint <= 0xFFFF) {
          // Three bytes
          machine->output(static_cast<uint8_t>(0xE0 | ((codepoint >> 12) & 0x0F)));
          machine->output(static_cast<uint8_t>(0x80 | ((codepoint >> 6) & 0x3F)));
          machine->output(static_cast<uint8_t>(0x80 | (codepoint & 0x3F)));
      } else if (codepoint <= 0x10FFFF) {
          // Four bytes
          machine->output(static_cast<uint8_t>(0xF0 | ((codepoint >> 18) & 0x07)));
          machine->output(static_cast<uint8_t>(0x80 | ((codepoint >> 12) & 0x3F)));
          machine->output(static_cast<uint8_t>(0x80 | ((codepoint >> 6) & 0x3F)));
          machine->output(static_cast<uint8_t>(0x80 | (codepoint & 0x3F)));
      }
    }

    void hookFinish() override {
      machine->output( End );
      machine->outputOK();
    }


  };
  using PrintString = PrintStringT<>;
}; // namespace ggg
#endif
