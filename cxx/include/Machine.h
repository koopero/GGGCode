#pragma once

#include <cstdio>
#include <limits>
#include "./Types.h"
#include "./List.h"
#include "./Command.h"
#include "./Matrix.h"
#include "./Solve.h"
#if GGGTX_ENABLE
#include "./Flow.h"
#endif
#if GGGSX_ENABLE
#include "./Stream.h"
#endif
#include "./ggg/Limits.h"
#include "./ggg/NumberOps.h"

namespace ggg {
  template <class T = DefaultTraits>
  struct MachineStateT {
    using Number = typename T::Number;

    GGG lineMode = GGG::Command;
    GGG expressionMode = GGG::Code;
    Char dataMode;  // holds a code from either the GGG or HexEncodings enum

    bool skipData = false;
    bool skipLine = false;

    #if GGGTX_ENABLE
    // Flow control: record the raw line source (comments excluded) so a capture
    // frame can store a procedure body verbatim; captureLine commits it on EOL.
    bool recording = true;
    bool captureLine = false;
    #endif

    // Reference parsing ($name / $name[subscript]). refInSub is true while the
    // bracketed subscript text is being captured into refSub; refHasSub records
    // that a subscript was present so finishReference resolves it instead of a
    // bare whole-register read.
    bool refInSub = false;
    bool refHasSub = false;
    bool refOffset = false;   // $x@[...]: yield coordinate offsets, not values
    int refDepth = 0;         // '[' nesting inside refSub ($r[$i[0]])
    String refSub;

    Index index = 0;
    Index col = 0;
    Index row = 0;

    Char code;
    Number value;
    String string;
    #if GGGTX_ENABLE
    String line;
    #endif
    String comment;
    String argBuffer;

    std::vector<Number> numbers;
    std::vector<Char> symbols;
    // Parallel to numbers: true where the component was written blank -- a
    // range symbol with no number before it (":2", "0|:2"). The slot keeps
    // symbol routing aligned; buildAxes leaves the field it would have filled
    // unwritten, and a blank start or end resolves like any omitted component.
    std::vector<bool> blanks;
    // The last data token ended its own expression -- a hex list group flushes
    // on its last nibble, a quoted string is delivered at its closing quote --
    // so a symbol right after it is a plain separator, not the start of a
    // blank-start range ("0G0A:5" keeps the 5 standalone).
    bool tokenEnded = false;

    // References written into the compound (V$r, V0:$n, V$x|$y). Each holds a
    // placeholder in numbers at `at` and is read when the compound is emitted:
    // a lone reference then streams straight from its register, and one inside
    // a range or axes fills its slot with every value it yields.
    struct PendingReference {
      size_t at;
      String name;
      bool hasSub;
      bool offset;
      String sub;
    };
    std::vector<PendingReference> refs;

    unsigned long hexAccum;
    Index hexDigit;
    Index hexDigitCount;
    bool hexNormalize;
    // A sign before the hex prefix ("-0I5A") negates every value it carries.
    bool hexNegative = false;

    uint32_t utf8Accum = 0;
    int utf8Remaining = 0;

    // A bare "-"/"+" that finishNumber could not turn into a number, held for the
    // constant that follows it ("-π"). Constants never reach finishNumber, so
    // without this the sign is discarded and the value comes out positive.
    bool pendingNegative = false;

    // Set when a quoted string just closed (the string is delivered at its
    // closing quote, leaving Code mode). Only then may a comma in Code mode
    // continue the value list -- E"a","b" delivers both strings, while a comma
    // after a space-ended argument ("V1 ,2") does NOT resume it (a space ends
    // the argument: EndArgument).
    bool afterQuote = false;
  };
  using MachineState = MachineStateT<>;


  template <class T = DefaultTraits>
  class MachineT {
  public:
    using Number = typename T::Number;

    MachineLimits limits;
    MachineStateT<T> state;
    CommandTypeT<T> *command = nullptr;
    // Request id (the O<id> arg) echoed on this line's return so it can be
    // correlated; defaults to 1, which renders the terminator as OK.
    Int requestId = 1;
    // Register table of matrices addressed by index (R) or name (L). Populated
    // by addRegister() -- e.g. grizzlar appends one entry per published buffer.
    List<MatrixBaseT<T>> *registers = new List<MatrixBaseT<T>>();
    List<CommandTypeT<T>> *commands = new List<CommandTypeT<T>>();
    #if GGGDX_ENABLE
    // Sorted stable EnumGroupIndex values used by the loaded command metadata.
    // D1/D5 walk this machine-scoped set, so extensions advertise only the
    // domains they actually make available.
    std::vector<Int> enumDomains;
    #endif

    #if GGGTX_ENABLE
    // Flow control: active control frames (the command gate consults the top
    // one), procedure bodies (T registers), and a pending-lines queue that T11
    // drains after the current line so re-running a body is not re-entrant.
    std::vector<ControlFrameT<T>*> frames;
    List<TProcedure> *procedures = new List<TProcedure>();
    std::vector<PendingItem> pending;
    bool draining = false;
    // The block of the line now running; null for host input.
    BlockRef currentBlock;

    // Procedures exported as asynchronous (T12), fired by the host via poll().
    // Insertion-ordered: due procedures run in the order they were exported.
    std::vector<AsyncProcedure> schedule;
    #endif

    #if GGGSX_ENABLE
    // gggsx streams (StreamCommands.h): their own register class, addressed
    // by index or name like buffers and procedures, and the sources and sinks
    // the host offers for S30 M to bind.
    List<StreamT<T>> *streams = new List<StreamT<T>>();
    std::vector<StreamBindingT<T>> streamBindings;

    // Host notifications, overridden like write(): a program bound a stream
    // to an offered name; values were pushed into a stream bound to a sink.
    virtual void onStreamBind( const String &, bool /* sink */ ) {}
    virtual void onStreamSink( const String & ) {}

    // Name, or a numeric string falling back to an index, as for registers.
    StreamT<T> * resolveStream( const String & ref ) {
      if ( ref.empty() ) return nullptr;
      StreamT<T> * s = streams->getByName( ref );
      if ( !s ) {
        bool numeric = true;
        for ( char c : ref ) if ( c < '0' || c > '9' ) { numeric = false; break; }
        if ( numeric ) s = streams->getByIndex( std::stoi( ref ) );
      }
      return s;
    }
    #endif

    MachineT() {
      resetLine();
    }

    virtual void setup() {}

    void resetLine() {
      state.col = 0;
      state.row++;
      state.code = '\0';
      state.hexAccum = 0;
      state.utf8Accum = 0;
      state.utf8Remaining = 0;
      state.tokenEnded = false;
      command = nullptr;
      requestId = 1;
      state.lineMode = GGG::Command;
      state.expressionMode = GGG::Code;
      state.argBuffer.clear();
      #if GGGTX_ENABLE
      state.line.clear();
      state.recording = true;
      state.captureLine = false;
      #endif
      state.refInSub = false;
      state.refHasSub = false;
      state.refOffset = false;
      state.refDepth = 0;
      state.refSub.clear();
      state.pendingNegative = false;
      state.hexNegative = false;
      state.afterQuote = false;
    }

    void run( String _code ) {
      for ( Char _char : _code ) {
        parse( _char );
      }
    }

    void input( String _code ) {
      run( _code );
    }

    void input( Char _char ) {
      parse( _char );
    }

    void parse( Char _char ) {
      if ( _char == End ) {
        finishLine();
        return;
      }

      #if GGGTX_ENABLE
      // Record raw line source for flow-control capture. Stops at a comment so
      // captured procedure bodies exclude comments (matches TS ParseLine).
      if ( state.recording ) {
        if ( _char == GGG::Comment ) state.recording = false;
        else state.line += _char;
      }
      #endif

      if ( state.expressionMode == GGG::Data && state.dataMode == GGG::StringToEOL ) {
        // StringToEOL
        state.argBuffer += _char;
        return;
      }

      if ( state.lineMode == GGG::Skip ) {
        // Skip
        return;
      }

      if ( _char == GGG::Comment ) {
        // Command Break / Comment ";"
        finishCommand();
        state.lineMode = GGG::Skip;
        return;
      }

      if ( state.lineMode == GGG::Comment ) {
        // Comment
        state.comment += _char;
        return;
      }


      if ( state.lineMode == GGG::Command || state.lineMode == GGG::Argument ) {
        // UTF-8 decoding outside quoted strings
        uint8_t byte = (uint8_t)_char;
        bool inQuotedContext = ( state.dataMode == GGG::Quote || state.dataMode == GGG::Escape );
        if ( !inQuotedContext && byte >= 0x80 ) {
          if ( state.utf8Remaining > 0 ) {
            if ( (byte & 0xC0) == 0x80 ) {
              state.utf8Accum = ( state.utf8Accum << 6 ) | ( byte & 0x3F );
              state.utf8Remaining--;
              if ( state.utf8Remaining == 0 ) {
                state.expressionMode = GGG::Encoding;
                Number uval;
                if ( !unitaryValue( state.utf8Accum, uval ) ) {
                  // Any other character decodes to its code point.
                  uval = (Number) state.utf8Accum;
                }
                // Both kinds feed the compound (state.numbers) rather than being
                // appended immediately, so a code point works as a range bound
                // exactly like a symbolic unitary does -- "V☃:9735" sweeps.
                pushCompoundNumber( uval * takePendingSign() );
              }
            } else {
              state.utf8Remaining = 0;
            }
          } else if ( byte >= 0xC0 ) {
            if ( state.dataMode == GGG::Number ) {
              finishNumber();
              state.expressionMode = GGG::Encoding;
            }
            if ( byte >= 0xF0 ) {
              state.utf8Accum = byte & 0x07;
              state.utf8Remaining = 3;
            } else if ( byte >= 0xE0 ) {
              state.utf8Accum = byte & 0x0F;
              state.utf8Remaining = 2;
            } else {
              state.utf8Accum = byte & 0x1F;
              state.utf8Remaining = 1;
            }
          }
          return;
        }

        // Actual expression
        switch( state.expressionMode ) {
          case GGG::Code:
            parseCode( _char );
            break;

          case GGG::Encoding:
            parseEncoding( _char );
            break;

          case GGG::Register:
            parseRegister( _char );
            break;

          case GGG::Data:
            parseData( _char );
            break;
    
          default:
            break;
        }
      }
    }

    // Symbolic unitary constants — map a Unicode code point to its value (mirrors
    // the irrational entries of UnitaryValues in ts/ggg/Language.ts). π/τ/φ/γ enter
    // as multi-byte UTF-8 code points. K/Z/N are the
    // exact unitaries and are handled separately. The literals are written at
    // NumberOps supplies the representation-specific spelling. The fixed-point
    // implementation constructs these constants from decimal digits with no
    // floating-point intermediate.
    // The ASCII unitary letters (K/Z/N). A number is COMPLETE when one arrives:
    // "5K" is two values, not the number "5K". Euler's e was retired precisely
    // so no unitary collides with the exponent marker, which must keep
    // accumulating into the number ("5e4" is 50000, not 5 then e).
    static bool isUnitaryAscii( Char _char ) {
      const Char u = CasedString( _char );
      return u == GGG::EncodedOne || u == EncodedZero || u == EncodedMinusOne;
    }

    // Can _char extend the decimal number already in argBuffer? Mirrors the float
    // grammar parseFloat accepts: digits, a single ".", a single exponent marker
    // after at least one digit, and a sign ONLY straight after that marker. Any
    // other character means the number is complete.
    bool numberCanContinue( Char _char ) const {
      const String &b = state.argBuffer;
      if ( _char >= '0' && _char <= '9' ) return true;

      const bool hasExp = b.find('e') != String::npos || b.find('E') != String::npos;

      if ( _char == '.' ) return !hasExp && b.find('.') == String::npos;

      if ( _char == 'e' || _char == 'E' ) {
        if ( hasExp ) return false;
        for ( Char c : b ) if ( c >= '0' && c <= '9' ) return true;
        return false;   // "e" with no digits before it is not an exponent
      }

      if ( _char == '-' || _char == '+' ) {
        return !b.empty() && ( b.back() == 'e' || b.back() == 'E' );
      }

      return false;
    }

    // A lone pending sign belongs to the constant that follows it ("-π" is
    // -3.14159). Consumed here because a constant never reaches finishNumber, so
    // the buffered sign would otherwise be dropped and the value come out
    // POSITIVE. Only a bare sign qualifies.
    Number takePendingSign() {
      bool negative = false;
      if ( state.dataMode == GGG::Number && ( state.argBuffer == "-" || state.argBuffer == "+" ) ) {
        negative = ( state.argBuffer == "-" );
        state.argBuffer.clear();
      } else if ( state.pendingNegative ) {
        negative = true;
      }
      state.pendingNegative = false;
      return negative ? (Number) -1 : (Number) 1;
    }

    static bool unitaryValue( uint32_t codepoint, Number &out ) {
      switch ( codepoint ) {
        case 0x03C0: out = NumberOps<Number>::pi();       return true;  // π  pi
        case 0x03C4: out = NumberOps<Number>::tau();      return true;  // τ  2π
        case 0x03C6: out = NumberOps<Number>::phi();      return true;  // φ  golden ratio
        case 0x221E: out = NumberOps<Number>::infinity(); return true; // ∞  infinity
        case 0x03B3: out = NumberOps<Number>::gamma();    return true;  // γ  Euler–Mascheroni
        default: return false;
      }
    }

    void parseCode( Char _char ) {
      if (  _char == ';' ) {
        skipToEndOfLine();
        return;
      }

      // A comma here can only follow a just-closed quoted string (a string value
      // is delivered at its closing quote, leaving Code mode). Continue the value
      // list under the same code, so E"a","b" delivers both strings -- mirrors the
      // TS parser + the number-list comma in parseEndOfNumber. Without this the
      // comma and everything after it are dropped. Any other character clears
      // the flag, so a comma after a space-ended argument ("V1 ,2": the space
      // already ran finishArg) is ignored rather than resuming the list.
      const bool afterQuote = state.afterQuote;
      state.afterQuote = false;
      if ( _char == Comma ) {
        if ( afterQuote ) resetEncoding();
        return;
      }

      if ( afterQuote && isUnitaryAscii( _char ) ) {
        // A unitary right after a closing quote is a value in the same list
        // (V"a"K is 97,1), as after a number -- not the code of a new argument.
        resetEncoding();
        parseEncoding( _char );
        return;
      }

      if (( _char >= 'a' && _char <= 'z' ) || ( _char >= 'A' && _char <= 'Z' )) {
        _char = std::toupper(_char);
        state.code = _char;
        // A trailing O<id> is the universal request id (captured in dataAppend),
        // so don't dispatch it to the command. O is reserved for this.
        if ( state.lineMode == GGG::Argument && command && _char != GGG::Okay ) {
          command->code = _char;
          command->hookCode();
        }
        state.expressionMode = GGG::Encoding;
        return;
      }

      // Anything else right after a closing quote continues the value list, as
      // in TS: V"a"5 is 97,5, V"a""b" is 97,98, V"a"$r reads the register.
      // Without this everything after the string up to the next argument was
      // dropped. A space still ends the argument.
      if ( afterQuote && _char != GGG::EndArgument ) {
        resetEncoding();
        parseEncoding( _char );
      }
    }

    static bool isInlineSpace( Char _char ) {
      return _char == '\t' || _char == '\r' || _char == '\v' || _char == '\f';
    }


    void parseEncoding( Char _char ) {
      if ( isInlineSpace( _char ) ) {
        // Between values the tab is a separator, as a comma is ("V0G0A\t:5" is
        // 10 then the range 0..5, as "V0G0A,:5" is).
        state.tokenEnded = false;
        return;
      }
      if ( parseEndOfNumber( _char ) ) {
        // We're done
      } else if ( _char == GGG::Comment ) {
        skipToEndOfLine();
      } else if ( _char == GGG::Zero ) {
        startNumber();
        bufferAppend( _char );
        state.dataMode = GGG::Zero;
      } else if ( _char == GGG::Quote ) {
        startQuotedString();
      } else if ( _char == GGG::Reference ) {
        // Start of a $name reference. A bare $name reads the whole register; a
        // following [subscript] selects specific indices (see parseRegister /
        // resolveReferenceSubscript).
        state.expressionMode = GGG::Register;
        state.argBuffer.clear();
        state.refSub.clear();
        state.refInSub = false;
        state.refHasSub = false;
        state.refOffset = false;
        state.refDepth = 0;
      } else if ( isNumberStart( _char ) ) {
        startNumber();
        bufferAppend( _char );
      } else if ( _char == GGG::StringToEOL ) {
        startStringToEOL();
      } else {
        // Unitary constants (K=1, Z=0, N=-1) are
        // values like any number: push them into the compound so they can be a
        // range/axis bound (K:5, Z>10), not emitted immediately. A following
        // separator is handled by the parseEndOfNumber() at the top of parseEncoding().
        Number uval;
        const Char cased = CasedString( _char );
        if ( unitaryValue( (uint32_t)(uint8_t)_char, uval ) ) {
          pushCompoundNumber( uval * takePendingSign() );
        } else if ( cased == GGG::EncodedOne ) {
          pushCompoundNumber( takePendingSign() );
        } else if ( cased == EncodedZero ) {
          pushCompoundNumber( Number( 0 ) );
        } else if ( cased == EncodedMinusOne ) {
          pushCompoundNumber( Number( -1 ) * takePendingSign() );
        } else if ( ( _char >= 'a' && _char <= 'z' ) || ( _char >= 'A' && _char <= 'Z' ) ) {
          // Any other letter where a value was expected is the CODE of the next
          // argument, exactly as it is once a number has started (see parseData).
          // "Vinf" is the empty argument V, then I carrying the unitary n.
          finishArg();
          parseCode( _char );
        }
      }
    }

    void parseAfterZero( Char _char ) {
      if ( _char == GGG::Reference ) {
        // As in parseData: a reference after "0" or "0:" (V0:$n) is a value.
        finishNumber();
        state.expressionMode = GGG::Encoding;
        parseEncoding( _char );
        return;
      }
      if ( !startHexPrefix( _char ) ) {
        state.expressionMode = GGG::Data;
        state.dataMode = GGG::Number;
        bufferAppend( _char );
      }
    }

    static bool isHexPrefix( Char _char ) {
      switch( toupper( _char ) ) {
        case HexNumber: case HexList1: case HexList2: case HexNorm1: case HexNorm2:
          return true;
      }
      return false;
    }

    // Start a hex value if _char is one of the prefix letters after "0".
    bool startHexPrefix( Char _char ) {
      switch( toupper( _char ) ) {
        case HexNumber: startHex( 0, false ); return true;
        case HexList1: startHex( 1, false ); return true;
        case HexList2: startHex( 2, false ); return true;
        case HexNorm1: startHex( 1, true );  return true;
        case HexNorm2: startHex( 2, true );  return true;
      }
      return false;
    }



    void parseData( Char _char ) {
      if ( state.dataMode == GGG::Quote ) {
        if ( _char == Quote ) {
          dataAppend( state.argBuffer );
          state.argBuffer.clear();
          // Leave quote mode cleanly so the trailing separator / following args
          // parse normally (a closing quote ends the string, not the line).
          state.expressionMode = GGG::Code;
          state.dataMode = GGG::Skip;
          state.afterQuote = true;
          // The string is the token; a symbol right after it separates rather
          // than opening a blank-start range, as in the TS trailing check.
          state.tokenEnded = true;
        } else if ( _char == Escape ) {
          state.dataMode = GGG::Escape;
        } else {
          bufferAppend( _char );
        }
      } else if ( state.dataMode == GGG::Escape ) {
        if ( _char == Quote ) {
          bufferAppend( _char );
        } else {
          bufferAppend( Escape );
          bufferAppend( _char );
        }
        state.dataMode = GGG::Quote;
      } else if ( isInlineSpace( _char ) ) {
        // Whitespace other than a space is ignored inside the value stream, as in
        // the TS parser: "V1,\t2" is 1,2 and "V1\t2" is an implicit list of two
        // values (the tab ends the current one; a digit after it starts a new
        // one, as the sign branch below does). A space still ends the argument
        // (EndArgument). An unfinished hex group is dropped, as in TS.
        finishCompound();
        // Like a comma, the tab separates: a range symbol after it opens a
        // blank-start range even when a hex group or string came before it.
        state.tokenEnded = false;
        resetEncoding();
        return;
      } else if ( parseEndOfNumber( _char ) ) {
        // We're done
      } else if ( state.dataMode == HexNumber ) {
        parseHex( _char );
      } else if ( state.dataMode == GGG::Zero ) {
        parseAfterZero( _char );
      } else if ( state.dataMode == GGG::Number ) {
        // A character the float grammar cannot absorb ENDS the number, and is then
        // re-dispatched in its own right rather than being swallowed into the
        // buffer. Without this "V5X10" parsed as the number "5X10" (yielding just
        // 5, the X10 lost) instead of V5 followed by the argument X10.
        if ( numberCanContinue( _char ) ) {
          bufferAppend( _char );
        } else if ( isHexPrefix( _char ) && state.argBuffer.size() == 2
            && state.argBuffer[1] == GGG::Zero
            && ( state.argBuffer[0] == '-' || state.argBuffer[0] == '+' ) ) {
          // A signed hex prefix ("-0X1F"). Without this the "-0" completed as a
          // number and the prefix letter began a new argument (V0 then X1, F).
          const bool negative = state.argBuffer[0] == '-';
          startHexPrefix( _char );
          state.hexNegative = negative;
        } else if ( isUnitaryAscii( _char ) ) {
          // A unitary is a VALUE: complete the number, then parse it in place.
          finishNumber();
          state.expressionMode = GGG::Encoding;
          parseEncoding( _char );
        } else if ( ( _char >= 'a' && _char <= 'z' ) || ( _char >= 'A' && _char <= 'Z' ) ) {
          // Any other letter is the CODE of a new argument. finishArg resets to
          // Code mode and fires the completed argument's hook.
          finishArg();
          parseCode( _char );
        } else if ( _char == '-' || _char == '+' || _char == GGG::Period ) {
          // A sign, or a second decimal point, begins another value under the
          // same code (an implicit list): "1.2.3" is 1.2 then .3.
          finishCompound();
          resetEncoding();
          parseEncoding( _char );
        } else if ( _char == GGG::Reference ) {
          // A reference is a value too, after a range symbol or axis (V0:$n,
          // V1|$x) as anywhere: complete any number, then start it in place.
          finishNumber();
          state.expressionMode = GGG::Encoding;
          parseEncoding( _char );
        } else {
          bufferAppend( _char );
        }
      } else if ( state.dataMode == HexNumber ) {
        parseHex( _char );
      }
    }


    bool parseEndOfNumber( Char _char ) {
      switch( _char ) {
        case EndArgument:
          finishCompound();
          finishArg();
          return true;

        case Comma:
          finishCompound();
          state.tokenEnded = false;
          resetEncoding();
          return true;

        case ':':
        case '/':
        case '>':
        case '<':
        case '*':
        case '|':
          finishNumber();
          // A symbol with no number before it (":2", "0|:2") writes a blank
          // component, so the symbol routing stays aligned and the bound
          // after it fills the range's end -- as the TS reference's blank slot
          // does. Without it the number slid into the slot before the symbol
          // (V:2 became the point 2, V0|:2 became 0|2). A token that ended
          // its own expression (a hex list group, a quoted string) leaves the
          // symbol a plain separator instead, so "0G0A:5" keeps its 5
          // standalone.
          if ( state.symbols.size() >= state.numbers.size() && !state.tokenEnded ) {
            state.numbers.push_back( Number( 0 ) );
            state.blanks.push_back( true );
          }
          state.tokenEnded = false;
          state.symbols.push_back( _char );
          // The symbol ends a value; the next one starts afresh, as in TS. Staying
          // in the old data mode folded the bound into the start: after "0x2:" the
          // hex accumulator took "5" as another nibble (V0x2:5 swept 2..37), "0x5"
          // after a decimal start read its x as a new argument (V2:0x5), and "-2"
          // after one began a new value instead of the bound (V1:-2).
          resetEncoding();
          return true;
      }
      return false;
    }

    void resetEncoding() {
      state.expressionMode = GGG::Encoding;
    }

    // Streaming $name reference parser. Accumulates the register name into
    // argBuffer; a bare reference reads the whole register (every scalar in
    // order). A '[' switches to capturing the subscript text into refSub up to
    // its ']', then resolveReferenceSubscript selects the indexed scalars.
    // Mirrors Solve.solveReference in TS.
    void parseRegister( Char _char ) {
      if ( state.refInSub ) {
        // Capture up to the ']' that matches the opening '[': a nested
        // reference's own subscript ($r[$i[0]]) is part of the text.
        if ( _char == GGG::SubscriptEnd && state.refDepth == 0 ) {
          state.refInSub = false;
          finishReference();
          return;
        }
        if ( _char == GGG::Subscript ) state.refDepth++;
        else if ( _char == GGG::SubscriptEnd ) state.refDepth--;
        state.refSub += _char;
        return;
      }
      bool isNameChar =
        ( _char >= 'a' && _char <= 'z' ) || ( _char >= 'A' && _char <= 'Z' ) ||
        ( _char >= '0' && _char <= '9' ) || _char == '_';
      if ( isNameChar ) {
        state.argBuffer += _char;
        return;
      }
      if ( _char == GGG::At ) {              // '@' -> offset reference ($x@[...])
        state.refOffset = true;
        return;
      }
      if ( _char == GGG::Subscript ) {       // '[' -> capture subscript
        state.refHasSub = true;
        state.refInSub = true;
        return;
      }
      finishReference();
      parseEndOfNumber( _char );             // handle space/comma/range terminator
    }

    // A finished reference joins the compound as one value, so it can be a range
    // bound or an axis (V0:$n, V$x|$y) like any number. What it reads is
    // resolved when the compound is emitted (emitCompound).
    void finishReference() {
      state.expressionMode = GGG::Encoding;
      // As pushCompoundNumber: with no separator before it, a value starts a new
      // compound ($r[0]$r).
      if ( !state.numbers.empty() && state.symbols.size() < state.numbers.size() ) {
        emitCompound();
      }
      state.refs.push_back( typename MachineStateT<T>::PendingReference{
        state.numbers.size(), state.argBuffer, state.refHasSub, state.refOffset, state.refSub } );
      state.numbers.push_back( Number( 0 ) );
      state.blanks.push_back( false );
      state.argBuffer.clear();
      state.refSub.clear();
      state.refInSub = false;
      state.refHasSub = false;
      state.refOffset = false;
      state.refDepth = 0;
    }

    // Resolve a register by name, falling back to an index lookup for a numeric
    // name (matches TS NamedList.get, so "0" resolves to register index 0). This
    // is the universal name-or-index resolution the R selector arg uses.
    MatrixBaseT<T> * resolveRegisterByName( const String & name ) {
      MatrixBaseT<T> * reg = registers->getByName( name );
      if ( !reg && !name.empty() ) {
        bool numeric = true;
        for ( char c : name ) if ( c < '0' || c > '9' ) { numeric = false; break; }
        if ( numeric ) reg = registers->getByIndex( std::stoi( name ) );
      }
      return reg;
    }

    // Hand fn every value a reference yields, as Solve.solveReference does in
    // the TS reference: a bare $name reads the whole register, $name[sub] the
    // value of every cell sub names, and $name@[sub] those cells' flat offsets.
    // An unknown register yields nothing.
    template <class F>
    void forEachReferenceValue( const String & name, bool hasSub, bool offset, const String & sub, F fn ) {
      MatrixBaseT<T> * reg = resolveRegisterByName( name );
      if ( !reg ) return;
      if ( !hasSub ) {
        Index n = reg->sizeScalar();
        for ( Index i = 0; i < n; i++ ) fn( reg->readScalarFloat( i, 0 ) );
        return;
      }
      forEachSubscriptCell( reg, sub, [&]( Number at ) {
        if ( offset ) {
          fn( at );
          return;
        }
        // Skips an unusable / out-of-range read (mirrors Solve.isUsable). The
        // guard is written as !( at >= 0 ) so it rejects a NaN index -- which
        // compares false against everything -- without naming NaN.
        if ( !( at >= 0 ) ) return;
        Number val;
        if ( reg->readScalarChecked( (Index) at, val ) ) fn( val );
      } );
    }

    // One subscript axis as every plain axis it stands for. Any component of an
    // axis may be a reference ($m[0|$x], $r[$i[0]:2]); one yielding several values
    // gives one axis per value, and one yielding none gives no axis at all.
    using AxisAlternatives = std::vector<RangeAxisT<T>>;
    // A comma-separated subscript segment: its axes, split at '|'.
    using SubscriptSegment = std::vector<AxisAlternatives>;

    // Fill the axis's fields from FieldStart on with each combination of the
    // values written into them, the earliest field varying slowest (as
    // Solve.expandAxisReferences does). source[f] is the written component that
    // filled field f, or -1.
    void expandAxisFields( RangeAxisT<T> axis, int field, const int *source,
                           const std::vector<std::vector<Number>> & slots, AxisAlternatives & out ) {
      if ( field == AxisFieldCount ) {
        out.push_back( axis );
        return;
      }
      if ( source[field] < 0 ) {
        expandAxisFields( axis, field + 1, source, slots, out );
        return;
      }
      for ( Number v : slots[ source[field] ] ) {
        switch ( field ) {
          case FieldStart:      axis.start = v; break;
          case FieldEnd:        axis.end = v; break;
          case FieldStep:       axis.step = v; break;
          case FieldCount:      axis.count = v; break;
          case FieldMultiplier: axis.multiplier = v; break;
        }
        expandAxisFields( axis, field + 1, source, slots, out );
      }
    }

    // An axis from its written components (slots: each the values one component
    // stands for -- a number itself, a reference everything it yields) and the
    // symbols between them. The symbols alone decide which field each component
    // fills, so the shape is built once and the values are put in after. blanks
    // marks the components written without a value (a symbol with no number
    // before it): their slots stay empty and their fields stay unwritten.
    AxisAlternatives expandAxis( const std::vector<std::vector<Number>> & slots, const std::vector<Char> & symbols,
                                 const std::vector<bool> & blanks = std::vector<bool>() ) {
      int source[ AxisFieldCount ];
      const RangeAxisT<T> shape = buildAxes<T>( std::vector<Number>( slots.size(), 0 ), symbols, &blanks, source )[0];
      AxisAlternatives out;
      expandAxisFields( shape, FieldStart, source, slots, out );
      return out;
    }

    static bool isReferenceNameChar( char c ) {
      return ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) ||
             ( c >= '0' && c <= '9' ) || c == '_';
    }

    // A subscript as its comma-separated segments, each a list of axes split at
    // '|'. Each axis is built on its own so a blank end or start next to a '|'
    // ("0:|1", ":|1", "1|:") stays on its own axis. A $name, $name[...] or
    // $name@[...] inside is resolved here, nested subscripts included, and fills
    // a component like a number does. Shared by the plain ($x[...]) and offset
    // ($x@[...]) resolvers.
    std::vector<SubscriptSegment> parseSubscriptSegments( const String & sub ) {
      std::vector<SubscriptSegment> segs;
      SubscriptSegment axes;
      std::vector<std::vector<Number>> slots;
      std::vector<Char> symbols;
      // Parallel to slots: a component written with no value (a symbol with no
      // number before it, ":2" or "0|:2"). Its slot stays empty, so buildAxes
      // leaves the field unwritten and it resolves like any omitted component.
      std::vector<bool> blanks;
      String num;
      bool seen = false;               // anything written in this segment yet
      // Same prefix parse as finishNumber, so both numeric entry points agree on
      // what a number is (and both tell "parsed nothing" the same way).
      auto flushNumber = [&]() {
        if ( num.empty() ) return;
        const char *begin = num.c_str();
        char *end = nullptr;
        const Number v = NumberOps<Number>::parse( begin, &end );
        if ( end != begin ) {
          slots.push_back( std::vector<Number>{ v } );
          blanks.push_back( false );
        }
        num.clear();
      };
      auto flushAxis = [&]() {
        flushNumber();
        axes.push_back( expandAxis( slots, symbols, blanks ) );
        slots.clear();
        symbols.clear();
        blanks.clear();
      };
      auto flushSegment = [&]() {
        flushNumber();
        if ( seen ) {
          flushAxis();
          segs.push_back( axes );
        }
        axes.clear();
        slots.clear();
        symbols.clear();
        blanks.clear();
        seen = false;
      };
      const size_t n = sub.size();
      for ( size_t i = 0; i < n; i++ ) {
        const char c = sub[i];
        if ( c == GGG::Reference ) {
          flushNumber();
          String name, inner;
          bool offset = false, hasSub = false;
          size_t j = i + 1;
          while ( j < n && isReferenceNameChar( sub[j] ) ) name += sub[j++];
          if ( j < n && sub[j] == GGG::At ) {
            offset = true;
            j++;
          }
          if ( j < n && sub[j] == GGG::Subscript ) {
            // Take the nested subscript up to the ']' that matches its '['.
            hasSub = true;
            int depth = 0;
            for ( j++; j < n; j++ ) {
              if ( sub[j] == GGG::SubscriptEnd && depth == 0 ) {
                j++;
                break;
              }
              if ( sub[j] == GGG::Subscript ) depth++;
              else if ( sub[j] == GGG::SubscriptEnd ) depth--;
              inner += sub[j];
            }
          }
          std::vector<Number> values;
          forEachReferenceValue( name, hasSub, offset, inner, [&]( Number v ) { values.push_back( v ); } );
          slots.push_back( values );
          blanks.push_back( false );
          seen = true;
          i = j - 1;
        } else if ( ( c >= '0' && c <= '9' ) || c == '.' || c == '+' || c == '-' ) {
          num += c;
          seen = true;
        } else if ( c == GGG::Comma ) {
          flushSegment();
        } else if ( c == GGG::NextAxis ) {
          flushAxis();
          seen = true;
        } else if ( c == GGG::Range || c == GGG::Uninclusive || c == '<' ||
                    c == GGG::Count || c == GGG::Multiplier ) {
          flushNumber();
          // A symbol with no component before it writes a blank component, so
          // the routing stays aligned and the bound after it fills the axis's
          // end (":2" is a range from a blank start, not the point 2) -- as
          // the streaming parser and the TS reference do.
          if ( symbols.size() >= slots.size() ) {
            slots.push_back( std::vector<Number>{} );
            blanks.push_back( true );
          }
          symbols.push_back( c );
          seen = true;
        }
        // any other char (whitespace, etc.) is ignored
      }
      flushSegment();
      return segs;
    }

    // Walk a multi-axis coordinate from its last axis down to axis 0, each axis
    // through every plain axis it stands for, handing fn each flat offset.
    // Mirrors Solve.coordinateOffsets.
    template <class F>
    void forEachCoordinate( const SubscriptSegment & axes, const std::vector<Number> & dims,
                            const std::vector<Number> & strides, size_t k, Number offset, F & fn ) {
      Number v;
      for ( auto & axis : axes[k] ) {
        CompoundExpansionT<T> expansion( AxisAlternatives{ axis }, std::vector<Number>{ dims[k] },
                                         std::vector<Number>{ strides[k] } );
        while ( expansion.next( v ) ) {
          if ( k == 0 ) fn( offset + v );
          else forEachCoordinate( axes, dims, strides, k - 1, offset + v, fn );
        }
      }
    }

    // The cells a subscript names, as flat offsets, each handed to fn. A
    // one-axis segment is a flat index (an open range runs to the end of the
    // register); a multi-axis segment (a|b) is a coordinate, each axis against
    // the register's own dimension and stride. Anything outside the register
    // names no cell. Mirrors Solve.subscriptOffsets (ts/ggg/Solve.ts).
    template <class F>
    void forEachSubscriptCell( MatrixBaseT<T> * reg, const String & sub, F fn ) {
      const Number size = (Number) reg->sizeScalar();
      for ( auto & axes : parseSubscriptSegments( sub ) ) {
        if ( axes.size() > 1 ) {
          // Axes beyond the register's rank have dimension 1; axis 0 has stride 1.
          std::vector<Number> dims, strides;
          Number stride = 1;
          for ( size_t k = 0; k < axes.size(); k++ ) {
            Number d = ( k < reg->dim.size() ) ? (Number) reg->dim[k] : 1;
            dims.push_back( d );
            strides.push_back( stride );
            stride *= d;
          }
          forEachCoordinate( axes, dims, strides, axes.size() - 1, 0, fn );
        } else {
          Number v;
          for ( auto & axis : axes[0] ) {
            CompoundExpansionT<T> expansion( AxisAlternatives{ axis }, size );
            while ( expansion.next( v ) ) {
              if ( v >= 0 && v < size ) fn( v );
            }
          }
        }
      }
    }


    void parseHex( Char _char ) {
      bool wasHex = false;
      int digit = 0;
      if ( (_char >= '0') && (_char <= '9') ) {
        digit = _char - '0';
        wasHex = true;
      } else if ( (_char >= 'A') && (_char <= 'F') ) {
        digit = _char - 'A' + 10;
        wasHex = true;
      } else if ( (_char >= 'a') && (_char <= 'f') ) {
        digit = _char - 'a' + 10;
        wasHex = true;
      }
      if ( wasHex ) {
        if ( state.hexDigit < 7 ) {
          state.hexAccum = ( state.hexAccum << 4 ) | digit;
          state.hexDigit++;
        }
        if ( state.hexDigitCount > 0 && state.hexDigit == state.hexDigitCount ) {
          Number value = state.hexAccum;
          if ( state.hexNormalize ) {
            value = NumberOps<Number>::ratio(
              state.hexAccum, (1 << ( state.hexDigit * 4 )) - 1
            );
          }
          state.numbers.push_back( state.hexNegative ? -value : value );
          state.blanks.push_back( false );
          state.hexDigit = 0;
          state.hexAccum = 0;
          finishCompound();
        }
      }
    }

    void finishNumber() {
      if ( state.dataMode == HexNumber && state.hexDigit > 0 && state.hexDigitCount == 0 ) {
        Number value = state.hexAccum;
        if ( state.hexNormalize ) {
          value = NumberOps<Number>::ratio(
            state.hexAccum, (1 << ( state.hexDigit * 4 )) - 1
          );
        }
        // Consumed: a later flush (the comma's finishCompound, then the argument's)
        // must not push the same digits again (V0x2,K was 2,1,2).
        state.hexAccum = 0;
        state.hexDigit = 0;
        pushCompoundNumber( state.hexNegative ? -value : value );
      } else if ( !state.argBuffer.empty() && ( state.dataMode == GGG::Number || state.dataMode == GGG::Zero ) ) {
        // NumberOps::parse consumes the longest valid numeric PREFIX, which is
        // what the reference's parseFloat does. A whole-buffer parse would throw
        // the number away entirely on a trailing float-syntax character -- "5e"
        // (exponent with no digits) or "5X" (hex-float prefix) -- instead of
        // yielding 5.
        //
        // Buffer is copied and cleared first: pushCompoundNumber can finish the
        // compound, which re-enters finishNumber.
        const String buf = state.argBuffer;
        state.argBuffer.clear();
        if ( buf == "-" || buf == "+" ) {
          state.pendingNegative = ( buf == "-" );
          return;
        }
        const char *begin = buf.c_str();
        char *end = nullptr;
        const Number parsed = NumberOps<Number>::parse( begin, &end );
        if ( end != begin ) {
          pushCompoundNumber( parsed );
        }
      }
    }

    // Feed a value into the compound. A value arriving with NO separator recorded
    // for its position starts a new value -- the reference parser completes a
    // value when the next one starts. Without this, buildAxes has no symbolBefore
    // to route the number by and silently drops it ("VK5", "V5K", "V<char><char>").
    void pushCompoundNumber( Number value ) {
      if ( !state.numbers.empty() && state.symbols.size() < state.numbers.size() ) {
        // emitCompound, NOT finishCompound: this can be reached from inside
        // finishNumber, and finishCompound would re-enter it with the number
        // still buffered.
        emitCompound();
      }
      state.numbers.push_back( value );
      state.blanks.push_back( false );
    }

    void finishCompound() {
      finishNumber();
      emitCompound();
    }

    // Flush whatever is already accumulated. Split out of finishCompound so the
    // adjacency guard can flush without re-running finishNumber.
    void emitCompound() {
      if ( state.numbers.empty() && state.symbols.empty() ) {
        state.refs.clear();
        state.blanks.clear();
        return;
      }
      if ( !state.refs.empty() ) {
        emitReferenceCompound();
      } else if ( state.numbers.size() == 1 && state.symbols.empty() ) {
        // Plain bare number -- no range / axis modifiers.
        dataAppend( state.numbers[0] );
      } else {
        // Range or multi-axis expression: fold numbers + symbols into axes and
        // stream them (mirrors ParseData.parseExpression + Solve in the TS
        // reference). CompoundExpansion is a lazy pull iterator -- one value at
        // a time, O(axes) memory, and cancellable mid-flight: we stop pulling
        // the moment skipData is set, since every further value would be
        // discarded by dataAppend anyway.
        CompoundExpansionT<T> expansion( buildAxes<T>( state.numbers, state.symbols, &state.blanks ) );
        Number value;
        while ( expansion.next( value ) ) {
          dataAppend( value );
          if ( state.skipData ) break;
        }
      }
      state.numbers.clear();
      state.symbols.clear();
      state.blanks.clear();
      state.refs.clear();
    }

    // A compound holding references. A lone reference streams its values straight
    // from the register. Otherwise each reference's values fill the slot it was
    // written in, one axis per value (Solve.expandAxisReferences), and the axes
    // are walked register-less as emitCompound's expansion walks them.
    void emitReferenceCompound() {
      if ( state.numbers.size() == 1 && state.symbols.empty() ) {
        const auto & ref = state.refs[0];
        forEachReferenceValue( ref.name, ref.hasSub, ref.offset, ref.sub,
                               [&]( Number v ) { dataAppend( v ); } );
        return;
      }
      std::vector<std::vector<Number>> slots;
      for ( Number v : state.numbers ) slots.push_back( std::vector<Number>{ v } );
      for ( const auto & ref : state.refs ) {
        std::vector<Number> & values = slots[ ref.at ];
        values.clear();
        forEachReferenceValue( ref.name, ref.hasSub, ref.offset, ref.sub,
                               [&]( Number v ) { values.push_back( v ); } );
      }
      // Split at '|' exactly where buildAxes would: numbers[i] opens a new axis
      // when the symbol before it (symbols[i-1]) is NextAxis. An axis over
      // numbers [a, b] keeps the symbols after each of its numbers, symbols[a..b];
      // the last of those is its trailing symbol, which only an open range reads.
      // The blank flags slice along with the slots, so a written-but-blank
      // component keeps its routing inside the axis that wrote it.
      const std::vector<Char> & symbols = state.symbols;
      const std::vector<bool> & blanks = state.blanks;
      const size_t n = state.numbers.size();
      SubscriptSegment axes;
      size_t a = 0;
      for ( size_t i = 1; i <= n; i++ ) {
        if ( i < n && !( i - 1 < symbols.size() && symbols[i-1] == GGG::NextAxis ) ) continue;
        std::vector<std::vector<Number>> axisSlots( slots.begin() + a, slots.begin() + i );
        std::vector<Char> axisSymbols;
        for ( size_t k = a; k < i && k < symbols.size(); k++ ) axisSymbols.push_back( symbols[k] );
        std::vector<bool> axisBlanks;
        for ( size_t k = a; k < i && k < blanks.size(); k++ ) axisBlanks.push_back( blanks[k] );
        axes.push_back( expandAxis( axisSlots, axisSymbols, axisBlanks ) );
        a = i;
      }
      emitAxes( axes, axes.size() - 1, Number( 0 ) );
    }

    // Walk register-less axes from the last down to axis 0, appending the sum of
    // one value from each (Solve.solveRangeAxes with no register). Stops, and
    // returns false, once skipData ends the argument.
    bool emitAxes( const SubscriptSegment & axes, size_t k, Number offset ) {
      Number v;
      for ( auto & axis : axes[k] ) {
        CompoundExpansionT<T> expansion( AxisAlternatives{ axis } );
        while ( expansion.next( v ) ) {
          if ( k == 0 ) {
            dataAppend( offset + v );
            if ( state.skipData ) return false;
          } else if ( !emitAxes( axes, k - 1, offset + v ) ) {
            return false;
          }
        }
      }
      return true;
    }

    void finishArg() {
      // Resolve a pending bare reference whose terminator was end-of-line (so
      // parseRegister never saw a separator).
      if ( state.expressionMode == GGG::Register ) {
        state.refInSub = false;
        finishReference();
      }
      finishCompound();
      switch ( state.expressionMode ) {
        case GGG::Data:
        case GGG::Encoding:
          // finishData();
          if ( state.lineMode == GGG::Argument && !state.skipData && command ) {
            command->hookArg();
          }
        break;

        default:
          break;
      }
      state.expressionMode = GGG::Code;
      state.lineMode = GGG::Argument;
      state.dataMode = GGG::Skip;
      state.skipData = false;
      state.pendingNegative = false;
      state.afterQuote = false;
      // The next argument starts with a clean slate: a hex group or string that
      // ended the last one must not make this argument's leading symbol a
      // plain separator ("...0G0A" then "V:2" is still a blank-start range).
      state.tokenEnded = false;
    }


    void finishCommand() {
      if ( state.lineMode == GGG::Argument ) {
        finishArg();
        if ( command ) {
          command->hookFinish();
        }
        state.lineMode = GGG::Skip;
      }
    }

    void finishString() {
      finishArg();
      if ( command ) {
        command->hookString();
      }
      resetLine();
    }

    void finishLine() {
      finishArg();
      if ( command ) {
        command->hookFinish();
      }
      #if GGGTX_ENABLE
      // Commit a captured body line to the top frame (gate decided Capture).
      if ( state.captureLine && !frames.empty() ) {
        frames.back()->captureLine( trimSource( state.line ) );
      }
      #endif
      resetLine();
      #if GGGTX_ENABLE
      drainPending();
      #endif
    }




    void skipToEndOfData() {
      state.expressionMode = GGG::Data;
      state.skipData = true;
    }

    void skipToEndOfLine() {
      state.lineMode = GGG::Comment;
    }

    void startNumber() {
      state.argBuffer.clear();
      state.expressionMode = GGG::Data;
      state.dataMode = GGG::Number;
    }

    void startHex( int _digitCount, bool _normalize ) {
      state.argBuffer.clear();
      state.expressionMode = GGG::Data;
      state.dataMode = HexNumber;
      state.hexDigitCount = _digitCount;
      state.hexNormalize = _normalize;
      state.hexNegative = false;
      state.hexAccum = 0;
      state.hexDigit = 0;
      // The prefix consumed the token even with no digits after it ("0G:5"):
      // a symbol right after it is a separator, not a blank-start range.
      state.tokenEnded = true;
    }

    void startQuotedString() {
      state.expressionMode = GGG::Data;
      state.dataMode = GGG::Quote;
    }

    void startStringToEOL() {
      state.argBuffer.clear();
      state.expressionMode = GGG::Data;
      state.dataMode = GGG::End;
    }

    void dataAppend( Number value ) {
      if ( state.skipData ) {
        return;
      }
      
      if ( state.lineMode == GGG::Command ) {
        skipToEndOfData();
        loadCommand( value );
        return;
      }

      // Universal request id: a trailing O<id> tags the command's return. O is
      // reserved for this -- no command uses O as an arg code.
      if ( state.code == GGG::Okay ) {
        requestId = (Int) value;
        return;
      }

      if ( command ) {
        command->code = state.code;
        command->number = value;
        command->hookNumber();
      }
    }

    void dataAppend( String value ) {
      if ( state.skipData ) {
        return;
      }

      if ( command ) {
        command->code = state.code;
        command->string = value;
        command->hookString();
      }
    }

    void bufferAppend( Char _char ) {
      state.argBuffer.push_back( _char );
    }


    void loadCommand( Number number ) {
      if ( state.code ) {
        int commandNumber = (int) number;

        String commandName( 1, state.code );
        commandName += std::to_string( commandNumber );

        #if GGGTX_ENABLE
        // Command gate: before dispatching a now-formalized command, let the top
        // control frame decide run/capture/skip/error. On capture/skip the rest
        // of the line is consumed (Skip mode) without dispatching command hooks;
        // source recording continues so the line can be committed at EOL.
        if ( !frames.empty() ) {
          CommandViewT<T> view{ commandName, state.code, number };
          CommandDecision decision = frames.back()->beforeCommand( *this, view );
          if ( decision != CommandDecision::Run ) {
            if ( decision == CommandDecision::Capture ) state.captureLine = true;
            else if ( decision == CommandDecision::Error ) outputFail( (Int) GGGFail::StackError );
            command = nullptr;
            state.lineMode = GGG::Skip;
            return;
          }
        }
        #endif

        CommandTypeT<T> *commandNext = commands->getByName( commandName );

        if ( commandNext ) {
          command = commandNext;
          command->hookCommand();
          state.expressionMode = GGG::Code;
          state.lineMode = GGG::Argument;
          return;
        } else {
          // An O-prefixed "command" is a return line echoed back as input (OK,
          // O7, OZ, OK F6 ...). Skip the whole line so its trailing args (e.g.
          // F6) are not re-parsed as commands -- mirrors the TS isBlankCommand
          // suppression.
          if ( state.code == GGG::Okay ) {
            command = nullptr;
            state.lineMode = GGG::Skip;
            return;
          }

          output( "; " );
          output( commandName );
          output( " ; command not found\n" );
          outputFail( (Int) GGGFail::CommandNotFound );
          command = nullptr;
        }
      }
    }

    void addCommand( CommandTypeT<T> * command ) {
      command->machine = this;
      commands->append( command );
      #if GGGDX_ENABLE
      registerCommandMetadata( command );
      #endif
    }

    #if GGGDX_ENABLE
    void addEnumDomain( Int domain ) {
      if ( domain < 0 ) return;
      auto at = enumDomains.begin();
      while ( at != enumDomains.end() && *at < domain ) ++at;
      if ( at == enumDomains.end() || *at != domain ) enumDomains.insert( at, domain );
    }

    void registerCommandMetadata( CommandTypeT<T> * command ) {
      for ( const auto &arg : command->args ) addEnumDomain( arg.domain );
      for ( Int domain : command->domains ) addEnumDomain( domain );
      for ( auto *record : command->records ) registerCommandMetadata( record );
    }
    #endif

    // Register table. append() assigns each matrix item->index in call order, so
    // addRegister() in buffer-index order makes getRegister(R) == that buffer.
    void addRegister( MatrixBaseT<T> * matrix ) {
      registers->append( matrix );
    }

    MatrixBaseT<T> * getRegister( Index index ) {
      return registers->getByIndex( index );
    }

    #if GGGTX_ENABLE
    // --- Control frames + procedures --------------------------------------

    void pushFrame( ControlFrameT<T> * frame ) {
      frames.push_back( frame );
    }

    void popFrame() {
      if ( !frames.empty() ) {
        delete frames.back();
        frames.pop_back();
      }
    }

    // Resolve a procedure body by name, optionally creating it. Bodies live in
    // the T-owned `procedures` list, addressable by name (L) or index (R).
    // Resolve a procedure the way R addresses any register: by name, or by a
    // numeric string falling back to an index. Same shape as
    // resolveRegisterByName above, which does this for matrices.
    TProcedure * resolveProcedure( const String & ref ) {
      if ( ref.empty() ) return nullptr;
      TProcedure * reg = procedures->getByName( ref );
      if ( !reg ) {
        bool numeric = true;
        for ( char c : ref ) if ( c < '0' || c > '9' ) { numeric = false; break; }
        if ( numeric ) reg = procedures->getByIndex( std::stoi( ref ) );
      }
      return reg;
    }

    TProcedure * getProcedure( const String & name, bool create ) {
      TProcedure * reg = procedures->getByName( name );
      if ( !reg && create ) {
        reg = new TProcedure();
        reg->name = name;
        procedures->append( reg );
      }
      return reg;
    }

    // --- Async procedures ------------------------------------------------
    // The language has bounded T9 V iteration but no unbounded loop construct.
    // Open-ended repetition comes from exporting a procedure (T12) and letting
    // the HOST call poll() -- on embedded that is
    // the difference between a runaway program costing ticks the host can stop
    // granting, and one that spins inside the parser until reset.

    // Schedule (or reschedule) a procedure. count 0 cancels; count < 0 runs it
    // indefinitely. Re-exporting a name replaces its schedule, mirroring T10's
    // silent redefine.
    bool scheduleProcedure( const String & name, TProcedure * body, unsigned long interval, long count ) {
      cancelProcedure( name );
      if ( count == 0 ) return true;              // G0 is a cancel, not a schedule
      if ( limits.maxAsync && (Int) schedule.size() >= limits.maxAsync ) {
        outputFail( (Int) GGGFail::QueueOverflow );
        return false;
      }
      AsyncProcedure entry;
      entry.name = name;
      entry.body = body;
      entry.interval = interval;
      entry.remaining = count;
      schedule.push_back( entry );
      return true;
    }

    void cancelProcedure( const String & name ) {
      for ( size_t i = 0; i < schedule.size(); ) {
        if ( schedule[i].name == name ) schedule.erase( schedule.begin() + i );
        else i++;
      }
    }

    // Fire every procedure whose interval has elapsed and drain their bodies.
    // Each fires AT MOST ONCE per poll: after a long gap the next deadline is
    // rebased on `now` rather than catching up, so a late host cannot trigger a
    // burst of queued bodies. Returns how many fired.
    Index poll( unsigned long now ) {
      Index fired = 0;
      // Iterate over a copy of the names: a body may reschedule or cancel.
      std::vector<String> names;
      for ( const auto & entry : schedule ) names.push_back( entry.name );

      for ( const auto & name : names ) {
        AsyncProcedure * entry = nullptr;
        for ( auto & candidate : schedule ) {
          if ( candidate.name == name ) { entry = &candidate; break; }
        }
        if ( !entry ) continue;

        if ( !entry->started ) {
          // First sight: the schedule starts from the host's clock.
          entry->started = true;
          entry->nextDue = now + entry->interval;
          if ( entry->interval > 0 ) continue;
        }
        if ( now < entry->nextDue ) continue;

        TProcedure * body = entry->body;
        if ( !body ) { cancelProcedure( name ); continue; }

        entry->nextDue = now + entry->interval;
        const bool done = ( entry->remaining > 0 && --entry->remaining <= 0 );
        std::vector<String> lines = body->lines;
        if ( done ) cancelProcedure( name );

        enqueueLines( lines );
        drainPending();
        fired++;
      }
      return fired;
    }

    // Queue procedure source lines to run after the current line. Inserting at
    // the front keeps nested calls (a body that runs another procedure) in the
    // right order, mirroring the TS splice-after-current. Bounded by maxQueue.
    // The lines run as one block (see Block).
    bool enqueueLines( const std::vector<String> & lines ) {
      BlockRef block = std::make_shared<Block>();
      block->lines = lines;
      return enqueueBlock( block );
    }

    bool enqueueBlock( const BlockRef & block ) {
      const size_t count = block->lines.size();
      if ( limits.maxQueue && (Int)( pending.size() + count ) > limits.maxQueue ) {
        outputFail( (Int) GGGFail::QueueOverflow );
        return false;
      }
      std::vector<PendingItem> items;
      for ( size_t i = 0; i < count; i++ ) items.push_back( { false, block, i, {} } );
      pending.insert( pending.begin(), items.begin(), items.end() );
      return true;
    }

    // Restart the block of the running line: drop what is left of it (its
    // lines, and a check left by an earlier restart) and queue all of its lines
    // again, to run next. `after` runs once they have. Returns false when the
    // running line belongs to no block (host input) or the queue is full.
    // Mirrors the TS Machine.restartBlock.
    bool restartBlock( std::function<void()> after ) {
      BlockRef block = currentBlock;
      if ( !block ) return false;
      for ( size_t i = 0; i < pending.size(); ) {
        if ( pending[i].block == block ) pending.erase( pending.begin() + i );
        else i++;
      }
      if ( !enqueueBlock( block ) ) return false;
      if ( after ) {
        PendingItem check;
        check.isCallback = true;
        check.block = block;
        check.callback = after;
        pending.insert( pending.begin() + block->lines.size(), check );
      }
      return true;
    }

    // Run a captured body once per value, writing each value into the iteration
    // register (callback) immediately before its body copy so the body reads the
    // current value via a reference ($name / $index). P selects the flat scalar
    // offset within the register. Bounded by maxQueue.
    void enqueueLoop( const std::vector<Number> & values, const std::vector<String> & body,
                      bool hasReg, bool regByName, const String & regName, Index regIndex,
                      Index regOffset = 0 ) {
      std::vector<PendingItem> items;
      for ( Number v : values ) {
        if ( hasReg ) {
          items.push_back( { true, nullptr, 0, [this, v, regByName, regName, regIndex, regOffset]() {
            this->setIterRegister( regByName, regName, regIndex, v, regOffset );
          } } );
        }
        // Each pass is its own block, so a jump restarts only the pass it is
        // in and the pass keeps its value.
        BlockRef block = std::make_shared<Block>();
        block->lines = body;
        for ( size_t i = 0; i < body.size(); i++ ) items.push_back( { false, block, i, {} } );
      }
      if ( limits.maxQueue && (Int)( pending.size() + items.size() ) > limits.maxQueue ) {
        outputFail( (Int) GGGFail::LoopOverflow );
        return;
      }
      pending.insert( pending.begin(), items.begin(), items.end() );
    }

    // Write a scalar at a flat offset in the iteration register, addressable by
    // name or index. An on-demand register is sized through that offset.
    void setIterRegister( bool byName, const String & name, Index index, Number value,
                          Index offset = 0 ) {
      MatrixBaseT<T> * reg = byName ? registers->getByName( name ) : registers->getByIndex( index );
      if ( !reg ) {
        const Index size =
          offset >= 0 && offset < std::numeric_limits<Index>::max()
          ? offset + 1
          : 1;
        auto * m = new Matrix<Number, false, T>( { size } );
        m->allocate();
        if ( byName ) m->name = name;
        addRegister( m );
        reg = m;
      }
      reg->writeScalarFloat( value, offset );
    }

    // Drain queued procedure/loop items by feeding lines back through the parser
    // and running callbacks. The re-entrancy guard lets a nested enqueue (from a
    // body line) push onto the front while this outer loop keeps draining in order.
    void drainPending() {
      if ( draining ) return;
      draining = true;
      // Bound the TOTAL work of one drain, not just the instantaneous queue
      // depth. Items are popped as they run, so pending.size() stays small and
      // the enqueueLines guard never trips on self-recursion -- a procedure that
      // runs itself would spin here forever, which on embedded means until
      // reset. (The TS queue accumulates instead, so its guard catches this.)
      // Only lines count, as in TS (callbacks do no work of their own), and not
      // lines a seek frame is passing over.
      Index processed = 0;
      while ( !pending.empty() ) {
        const bool free = pending.front().isCallback
          || ( !frames.empty() && frames.back()->free() );
        if ( !free && limits.maxQueue && ++processed > limits.maxQueue ) {
          pending.clear();
          outputFail( (Int) GGGFail::QueueOverflow );
          break;
        }
        PendingItem item = pending.front();
        pending.erase( pending.begin() );
        if ( item.isCallback ) {
          if ( item.callback ) item.callback();
        } else {
          String line = item.line() + (char) GGG::End;
          currentBlock = item.block;
          for ( Char c : line ) parse( c );
          currentBlock = nullptr;
        }
      }
      draining = false;
    }
    #else
    // Keep the host polling surface stable when flow control is compiled out.
    Index poll( unsigned long ) { return 0; }
    #endif

    // All command output funnels through write(). Override it to redirect
    // output -- e.g. to a buffer for conformance tests, or to Serial on an
    // embedded target. The fallback uses byte I/O rather than iostreams so a
    // fixed-only firmware does not link the floating-point locale machinery.
    virtual void write( const String &str ) {
      std::fwrite( str.data(), 1, str.size(), stdout );
    }

    void output( String str ) {
      write( str );
    }

    void output( Char chr ) {
      write( String( 1, chr ) );
    }

    void outputInteger( Int value ) {
      write( std::to_string( value ) );
    }

    // Render the O<id> head: the id via the unitary encoding (1->K, 0->Z, -1->N,
    // else the integer), so the default id 1 reads OK.
    void outputOkayValue( Int value ) {
      if ( value == 1 ) {
        output( GGG::EncodedOne );
      } else if ( value == 0 ) {
        output( EncodedZero );
      } else if ( value == -1 ) {
        output( EncodedMinusOne );
      } else {
        outputInteger( value );
      }
    }

    // Success return: the O<id> terminator (default id 1 -> OK).
    void outputOK() {
      output( GGG::Okay );
      outputOkayValue( requestId );
      output( GGG::End );
    }

    // Failure return: the same O<id> terminator plus an F<code> arg (and optional
    // comment). The presence of the F arg -- not the id -- is what signals failure.
    void outputFail( Int code, const char* comment = nullptr ) {
      output( GGG::Okay );
      outputOkayValue( requestId );
      output( GGG::EndArgument );
      output( GGG::Failure );
      outputInteger( code );
      if ( comment && comment[0] ) {
        output( String( "; " ) );
        output( String( comment ) );
      }
      output( GGG::End );
    }
  };
  using Machine = MachineT<>;

}; // namespace ggg
