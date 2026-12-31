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

      for ( size_t i = 0; i < string.size(); ) {
        unsigned point;
        i += readCharacter( string, i, point );
        number = (Number) point;
        printNumber();
      }
    }

    void hookFinish() override {
      machine->output( End );
      machine->outputOK();
    }
  };
  using PrintNumbers = PrintNumbersT<>;

  // Text and numbers in the order given. Two numbers in a row have a comma
  // between them, as in a list; text joins what is next to it.
  template <class T = DefaultTraits>
  class PrintStringT : virtual public CommandTypeT<T> {
    bool afterNumber = false;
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
      afterNumber = false;
      machine->output( Comment );
    }
    void hookString() override {
      String text = string;
      for ( Char &c : text ) c = inComment( c );
      machine->output( text );
      afterNumber = false;
    }

    void hookNumber() override {
      if ( afterNumber ) machine->output( GGG::Comma );
      machine->output( FormatNumber( number ) );
      afterNumber = true;
    }

    void hookFinish() override {
      machine->output( End );
      machine->outputOK();
    }


  };
  using PrintString = PrintStringT<>;
}; // namespace ggg
#endif
