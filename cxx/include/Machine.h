#pragma once

#include <cstdio>
#include <limits>
#include "./Types.h"
#include "./List.h"
#include "./Command.h"
#include "./Matrix.h"
#include "./Solve.h"
#include "./Memory.h"
#include "./Work.h"
#include <deque>
#include <algorithm>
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
    // Where the recorder is in the line, so a ";" inside a quoted string or
    // after a backtick is kept as text (matches TS commentIndexOutsideString).
    bool recQuoted = false;
    bool recEscaped = false;
    bool recToEOL = false;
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
    Number hexNumber = Number( 0 );    // a 0X number, which can have any length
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

    // What the running line may still solve (limits.maxValues): values handed
    // to its command, and solver steps, which also pay for the cells a
    // subscript passes over ("$r[0:∞]"). Fuel below 0 means the line is over
    // its limit; solving stops, and finishCommand fails it.
    Index values = 0;
    long fuel = 0;
    int solveDepth = 0;       // references being read inside one another

    Index length = 0;         // characters taken in, for limits.maxLineLength
    // Why the line was stopped, or nullptr while it is within its limits.
    const char *fault = nullptr;
  };
  using MachineState = MachineStateT<>;


  template <class T = DefaultTraits>
  class MachineT {
  public:
    using Number = typename T::Number;

    MachineLimits limits;
    // What the program holds of limits.maxMemory. Declared before everything
    // that reserves from it, so it outlives them all.
    MemoryBudget memory { limits };
    // What the program has done of limits.maxWork.
    WorkMeter meter { limits, []( void *machine ) { return static_cast<MachineT *>( machine )->shouldStop(); }, this };
    MachineStateT<T> state;
    // What the running line holds; given back when the line ends.
    MemoryCharge lineCharge;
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
    std::deque<PendingItem> pending;
    bool draining = false;
    // The block of the line now running; null for host input.
    BlockRef currentBlock;

    // Procedures exported as asynchronous (T12), fired by the host via poll().
    // Insertion-ordered: due procedures run in the order they were exported.
    std::vector<AsyncProcedure> schedule;
    unsigned long scheduled = 0;   // entries made so far, for their ids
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

    // Name, or an all-digits name falling back to an index, as for registers.
    StreamT<T> * resolveStream( const String & ref ) {
      if ( ref.empty() ) return nullptr;
      StreamT<T> * s = streams->getByName( ref );
      return s ? s : streams->getByIndex( indexFromName( ref ) );
    }
    #endif

    MachineT() {
      resetLine();
    }
    MachineT( const MachineT & ) = delete;
    MachineT & operator=( const MachineT & ) = delete;

    // Frees what programs made. The host's matrices and commands stay the
    // host's, and may be gone already, so nothing here may look at them: only
    // reset() puts a host's matrices back as they were.
    virtual ~MachineT() {
      clearWork();
      clearStreams();
      for ( MatrixBaseT<T> * m : made ) { m->release(); delete m; }
    }

    // --- Reset ------------------------------------------------------------
    //
    // Put the machine back as the host set it up, whatever a program has done:
    // no half-read line, open block, queued or scheduled work, procedures,
    // streams or program-made buffers. The host's own matrices stay, under the names and
    // shapes they had, with whatever values the program left in them; commands
    // and limits stay too. Everything a program made is deleted, so a host must
    // not keep a pointer to it across a reset.
    //
    // Safe at any time, from inside write() or a command too. While a line is
    // running the reset breaks into it at the next unit of work, and the rest
    // of the text being run is dropped. Nothing is printed, except the end
    // of an unfinished output line.
    void reset() {
      resetRequested = true;
      meter.interrupt();
      if ( !busy ) finishReset();
    }

    // The machine is as the host set it up again. A host drops its pointers to
    // what programs made, and an extension that keeps memory of its own frees it
    // and releases what it reserved.
    virtual void onReset() {}

    // Asked about every WorkMeter::AskEvery units of work. Return true to stop
    // the running line, and what it queued, with LimitExceeded: when a deadline
    // has passed, say. It may call reset() instead.
    virtual bool shouldStop() { return false; }

    // Pay for work about to be done, in a command that loops. False when the
    // command should return at once: the machine reports why.
    bool work( std::int64_t units = 1 ) { return meter.spend( units ); }

    // True once the running line should stop: it is over limits.maxWork, the
    // host said so, or a reset is waiting.
    bool stopping() const { return meter.over(); }

    // Report that the work ran out, once, and stop the run.
    void stopWork() {
      const char *why = meter.reason();
      if ( !why || workReported ) return;
      workReported = true;
      abortRun( (Int) GGGFail::LimitExceeded, why );
    }

  private:
    volatile bool resetRequested = false;
    int busy = 0;                    // calls to parse() or poll() under way
    uint32_t resets = 0;
    bool workReported = false;
    // The matrices in `registers` that programs made.
    std::vector<MatrixBaseT<T>*> made;

    // A line of the host's, or a poll, starts with its whole allowance.
    void renewWork() {
      meter.renew();
      workReported = false;
    }

    void finishReset() {
      resetRequested = false;
      meter.clearInterrupt();
      renewWork();
      resets++;
      clearProgram();
      onReset();
      state = MachineStateT<T>();
      endCommand();
      if ( midLine ) output( GGG::End );
      resetLine();
    }

    // Drop open blocks, queued and scheduled work, and procedures.
    void clearWork() {
      #if GGGTX_ENABLE
      clearFrames();
      freeAll( pending, frames, schedule );
      currentBlock = nullptr;
      draining = false;
      procedures->removeIf( []( TProcedure * ) { return true; }, []( TProcedure * p ) { delete p; } );
      #endif
      queueCharge.clear();
      lineCharge.clear();
    }

    // Drop the streams programs opened. What the host offers stays on offer.
    void clearStreams() {
      #if GGGSX_ENABLE
      for ( auto &binding : streamBindings ) binding.stream = nullptr;
      streams->removeIf( []( StreamT<T> * ) { return true; }, []( StreamT<T> * s ) { delete s; } );
      #endif
    }

    void clearProgram() {
      clearWork();
      clearStreams();
      // Program-made buffers go first, so there is room to give the host's
      // matrices their shapes back.
      registers->removeIf( []( MatrixBaseT<T> * m ) { return m->machineCreated; },
        []( MatrixBaseT<T> * m ) { m->release(); delete m; } );
      made.clear();
      bool renamed = false;
      for ( Index i = 0; i < registers->count(); i++ ) {
        MatrixBaseT<T> * m = registers->getByIndex( i );
        m->watched = false;
        Regions().swap( m->dirty );
        m->watchSpec.clear();
        m->watchRank = 0;
        m->watchCharge.clear();
        // Text a program put in a host's matrix is the host's from now on.
        m->charge.clear();
        if ( !m->changedByProgram ) continue;
        m->changedByProgram = false;
        m->name = m->hostName;
        renamed = true;
        // If the memory isn't there the matrix keeps the shape it has.
        if ( m->dim != m->hostDim ) m->reshape( m->hostDim );
      }
      if ( renamed ) registers->removeIf( []( MatrixBaseT<T> * ) { return false; }, []( MatrixBaseT<T> * ) {} );
    }

    // Marks parse() and poll() as running, and does a reset asked for meanwhile
    // once the outermost of them is done.
    struct Busy {
      MachineT &machine;
      explicit Busy( MachineT &m ) : machine( m ) { machine.busy++; }
      ~Busy() { if ( --machine.busy == 0 && machine.resetRequested ) machine.finishReset(); }
    };

  public:
    MemoryCharge queueCharge;        // the pending queue

    // Reserve memory for something the running line keeps until it ends. When
    // there is none the line stops, and fails when it finishes.
    bool hold( size_t bytes ) {
      if ( state.fault ) return false;
      if ( lineCharge.add( memory, MemoryPool::Work, bytes ) ) return true;
      stopLine( "out of memory" );
      return false;
    }

    void stopLine( const char *why ) {
      if ( !state.fault ) state.fault = why;
      stopSolving();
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
      state.length = 0;
      state.fault = nullptr;
      lineCharge.clear();
      // A very long line must not leave its buffers behind.
      shrink( state.argBuffer );
      shrink( state.refSub );
      #if GGGTX_ENABLE
      shrink( state.line );
      #endif
      state.numbers.clear();
      state.symbols.clear();
      state.blanks.clear();
      state.refs.clear();
      shrink( state.numbers );
      shrink( state.symbols );
      shrink( state.refs );
      startSolving();
      state.lineMode = GGG::Command;
      state.expressionMode = GGG::Code;
      state.argBuffer.clear();
      #if GGGTX_ENABLE
      state.line.clear();
      state.recording = true;
      state.recQuoted = false;
      state.recEscaped = false;
      state.recToEOL = false;
      state.captureLine = false;
      #endif
      state.refInSub = false;
      state.refHasSub = false;
      state.refOffset = false;
      state.refDepth = 0;
      state.refSub.clear();
      state.pendingNegative = false;
      state.skipData = false;            // a tab after the command left it on
      state.hexNegative = false;
      state.afterQuote = false;
    }

    // Give back a buffer that grew large. Its contents are done with.
    template <class C>
    static void shrink( C &buffer ) {
      if ( buffer.capacity() > 256 ) C().swap( buffer );
    }

    // How deep references and axes may nest. Reading one recurses, and the line
    // that writes them can be any length.
    static constexpr int maxNesting = 64;

    void startSolving() {
      if ( state.fault ) return;
      state.values = 0;
      state.solveDepth = 0;
      // Room for a few steps per value: a subscript's steps and its reads.
      state.fuel = limits.maxValues ? 4L * limits.maxValues : std::numeric_limits<long>::max();
    }
    bool overLimit() const { return state.fuel < 0 || meter.over(); }
    void stopSolving() { state.fuel = -1; }
    // Pay for one step. False once the line is over its limit.
    bool spend() { return !overLimit() && --state.fuel >= 0 && meter.spend(); }

    void run( String _code ) {
      const uint32_t before = resets;
      for ( Char _char : _code ) {
        parse( _char );
        if ( resets != before || resetRequested ) return;
      }
    }

    void input( String _code ) {
      run( _code );
    }

    void input( Char _char ) {
      parse( _char );
    }

    void parse( Char _char ) {
      Busy running( *this );
      if ( _char == End ) {
        finishLine();
        return;
      }

      // A line past its limits: read on to its end, keeping nothing.
      if ( state.fault ) return;
      if ( takesText() ) {
        // The text is held up to three times over (the line, the token, a
        // subscript), and a token's characters can each become a number.
        if ( limits.maxLineLength && ++state.length > limits.maxLineLength ) {
          stopLine( "line too long" );
          return;
        }
        if ( !hold( 4 ) ) return;
      }

      #if GGGTX_ENABLE
      // Record raw line source for flow-control capture. Stops at a comment so
      // captured procedure bodies exclude comments (matches TS ParseLine).
      if ( state.recording ) {
        if ( state.recEscaped ) state.recEscaped = false;
        else if ( state.recQuoted && _char == GGG::Escape ) state.recEscaped = true;
        else if ( !state.recToEOL && _char == GGG::Quote ) state.recQuoted = !state.recQuoted;
        else if ( !state.recQuoted && _char == GGG::StringToEOL ) state.recToEOL = true;
        else if ( !state.recQuoted && !state.recToEOL && _char == GGG::Comment ) state.recording = false;
        // Only a line to be captured is wanted again. Until its command is known
        // that could be any line under an open block.
        if ( state.recording && !frames.empty() ) state.line += _char;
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

      if ( !numberCanContinue( _char ) ) splitOpenExponent();

      const bool inQuotedString = state.expressionMode == GGG::Data
        && ( state.dataMode == GGG::Quote || state.dataMode == GGG::Escape );
      if ( _char == GGG::Comment && !inQuotedString ) {
        // Command Break / Comment ";" -- inside a quoted string it is text,
        // as in TS ParseLine's commentIndexOutsideString.
        finishCommand();
        state.lineMode = GGG::Skip;
        return;
      }

      if ( state.lineMode == GGG::Comment ) {
        // Comment
        return;
      }


      if ( state.lineMode == GGG::Command || state.lineMode == GGG::Argument ) {
        // UTF-8 decoding outside quoted strings
        uint8_t byte = (uint8_t)_char;
        bool inQuotedContext = ( state.dataMode == GGG::Quote || state.dataMode == GGG::Escape );
        // A subscript's text is kept whole and read when the reference is.
        const bool inSubscript = state.expressionMode == GGG::Register && state.refInSub;
        if ( !inQuotedContext && !inSubscript && byte >= 0x80 ) {
          if ( state.expressionMode == GGG::Register ) finishReference();
          if ( state.utf8Remaining > 0 ) {
            if ( (byte & 0xC0) == 0x80 ) {
              state.utf8Accum = ( state.utf8Accum << 6 ) | ( byte & 0x3F );
              state.utf8Remaining--;
              // Between arguments it is stray text, as a digit there is: the
              // space in "V7 π" ended V. Only right after a closing quote does
              // the value list go on.
              const bool stray = state.expressionMode == GGG::Code && !state.afterQuote;
              if ( state.utf8Remaining == 0 && !stray ) {
                if ( state.afterQuote ) resetEncoding();
                state.afterQuote = false;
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
            if ( state.expressionMode == GGG::Data && ( state.dataMode == GGG::Number
              || state.dataMode == GGG::Zero || state.dataMode == HexNumber ) ) {
              if ( state.dataMode == HexNumber ) finishCompound();
              else finishNumber();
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
      return numberContinues( state.argBuffer, _char );
    }

    static bool numberContinues( const String &b, Char _char ) {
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

    // Whether a number ends in an exponent with no digits yet: "1e" or "1e-".
    static bool exponentOpen( const String &b ) {
      if ( b.empty() ) return false;
      size_t last = b.size() - 1;
      if ( last && ( b[last] == '-' || b[last] == '+' ) ) last--;
      return b[last] == 'e' || b[last] == 'E';
    }

    // The e of "1e" turned out to be no exponent, so it is the code of the next
    // argument like any other letter, and a sign after it is that argument's.
    void splitExponent() {
      const size_t at = state.argBuffer.find_last_of( "eE" );
      const String tail = state.argBuffer.substr( at );
      state.argBuffer.resize( at );
      finishArg();
      parseCode( tail[0] );
      if ( tail.size() > 1 ) parseEncoding( tail[1] );
    }
    void splitOpenExponent() {
      if ( state.expressionMode == GGG::Data && state.dataMode == GGG::Number && exponentOpen( state.argBuffer ) )
        splitExponent();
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
        case 0x2205:                                                   // ∅  not a number
          // 0 for a number type that has no NaN, such as fixed point.
          out = NumberOps<Number>::infinity() - NumberOps<Number>::infinity();
          return true;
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
        if ( afterQuote ) {
          state.tokenEnded = false;     // V"a",:3 is 97 then 0..3
          resetEncoding();
        }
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
        // A string before this ended its own argument, not this one's first
        // token: in L"k" S:2 the ":2" is still a range from a blank start.
        state.tokenEnded = false;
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
        // 10 then the range 0..5, as "V0G0A,:5" is), and ends a unitary.
        if ( state.symbols.size() < state.numbers.size() ) emitCompound();
        state.tokenEnded = false;
        return;
      }
      if ( parseEndOfNumber( _char ) ) {
        // We're done
      } else if ( _char == GGG::Comment ) {
        skipToEndOfLine();
      } else if ( _char == GGG::Zero ) {
        // Even if only an empty hex prefix comes of it, the value before is
        // complete: V1:π0X*5 is 1,2,3 then 5.
        if ( state.symbols.size() < state.numbers.size() ) emitCompound();
        startNumber();
        bufferAppend( _char );
        state.dataMode = GGG::Zero;
      } else if ( _char == GGG::Quote ) {
        // What came before it is a value of its own, and comes first.
        state.pendingNegative = false;
        emitCompound();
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
        // Even if only a sign comes of it, the value before is complete.
        if ( state.symbols.size() < state.numbers.size() ) emitCompound();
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
          takePendingSign();                 // the sign is this zero's, not the next value's
          pushCompoundNumber( Number( 0 ) );
        } else if ( cased == EncodedMinusOne ) {
          pushCompoundNumber( Number( -1 ) * takePendingSign() );
        } else if ( ( _char >= 'a' && _char <= 'z' ) || ( _char >= 'A' && _char <= 'Z' ) ) {
          // Any other letter where a value was expected is the CODE of the next
          // argument, exactly as it is once a number has started (see parseData).
          // "Vinf" is the empty argument V, then I carrying the unitary n.
          finishArg();
          parseCode( _char );
        } else {
          // Anything else means nothing here and only separates values: V1#2 is
          // 1,2. A sign before it signs nothing.
          state.pendingNegative = false;
          if ( state.symbols.size() < state.numbers.size() ) emitCompound();
          state.tokenEnded = false;
        }
      }
    }

    void parseAfterZero( Char _char ) {
      if ( !startHexPrefix( _char ) ) {
        // An ordinary number that starts with 0. What follows may go on with it
        // ("0.5") or end it, as after any number: X0Y0, V0-1, V0$n.
        state.expressionMode = GGG::Data;
        state.dataMode = GGG::Number;
        parseData( _char );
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



    static void appendUtf8( String &out, uint32_t point ) {
      if ( point < 0x80 ) out += (Char) point;
      else if ( point < 0x800 ) {
        out += (Char) ( 0xC0 | ( point >> 6 ) );
        out += (Char) ( 0x80 | ( point & 0x3F ) );
      } else if ( point < 0x10000 ) {
        out += (Char) ( 0xE0 | ( point >> 12 ) );
        out += (Char) ( 0x80 | ( ( point >> 6 ) & 0x3F ) );
        out += (Char) ( 0x80 | ( point & 0x3F ) );
      } else {
        out += (Char) ( 0xF0 | ( point >> 18 ) );
        out += (Char) ( 0x80 | ( ( point >> 12 ) & 0x3F ) );
        out += (Char) ( 0x80 | ( ( point >> 6 ) & 0x3F ) );
        out += (Char) ( 0x80 | ( point & 0x3F ) );
      }
    }

    static int hexDigitOf( Char c ) {
      if ( c >= '0' && c <= '9' ) return c - '0';
      if ( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
      if ( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
      return -1;
    }

    // The four hex digits of a "\uXXXX" escape at `at`, or -1.
    static long hexEscape( const String &text, size_t at ) {
      if ( at + 4 > text.size() ) return -1;
      long unit = 0;
      for ( size_t i = at; i < at + 4; i++ ) {
        const int digit = hexDigitOf( text[i] );
        if ( digit < 0 ) return -1;
        unit = unit * 16 + digit;
      }
      return unit;
    }

    // The JSON escapes of a quoted string. A backslash before anything else
    // stands for itself. Mirrors unescapeString in ts/ggg/ParseData.ts.
    static String unescapeString( const String &text ) {
      String out;
      for ( size_t i = 0; i < text.size(); i++ ) {
        if ( text[i] != GGG::Escape || i + 1 >= text.size() ) { out += text[i]; continue; }
        const Char c = text[++i];
        switch ( c ) {
          case '"': case '\\': case '/': out += c; break;
          case 'b': out += '\b'; break;
          case 'f': out += '\f'; break;
          case 'n': out += '\n'; break;
          case 'r': out += '\r'; break;
          case 't': out += '\t'; break;
          case 'u': {
            long point = hexEscape( text, i + 1 );
            if ( point < 0 ) { out += "\\u"; break; }
            i += 4;
            if ( point >= 0xD800 && point < 0xDC00 && i + 2 < text.size()
              && text[i + 1] == '\\' && text[i + 2] == 'u' ) {
              const long low = hexEscape( text, i + 3 );
              if ( low >= 0xDC00 && low < 0xE000 ) {
                point = 0x10000 + ( ( point - 0xD800 ) << 10 ) + ( low - 0xDC00 );
                i += 6;
              }
            }
            // Half a surrogate pair is no character.
            if ( point >= 0xD800 && point < 0xE000 ) point = 0xFFFD;
            appendUtf8( out, (uint32_t) point );
            break;
          }
          default: out += '\\'; out += c;
        }
      }
      return out;
    }

    void parseData( Char _char ) {
      if ( state.dataMode == GGG::Quote ) {
        if ( _char == Quote ) {
          dataAppend( unescapeString( state.argBuffer ) );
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
        // Kept as written; unescapeString reads it once the string has closed.
        bufferAppend( Escape );
        bufferAppend( _char );
        state.dataMode = GGG::Quote;
      } else if ( isInlineSpace( _char ) ) {
        // Whitespace other than a space is ignored inside the value stream, as in
        // the TS parser: "V1,\t2" is 1,2 and "V1\t2" is an implicit list of two
        // values (the tab ends the current one; a digit after it starts a new
        // one, as the sign branch below does). A space still ends the argument
        // (EndArgument). An unfinished hex group is dropped, as in TS.
        const bool hex = state.dataMode == HexNumber;
        finishNumber();
        if ( hex || state.symbols.size() < state.numbers.size() ) emitCompound();
        state.pendingNegative = false;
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
        } else if ( _char == GGG::Reference ) {
          // A reference is a value too, after a range symbol or axis (V0:$n,
          // V1|$x) as anywhere: complete any number, then start it in place.
          finishNumber();
          state.expressionMode = GGG::Encoding;
          parseEncoding( _char );
        } else {
          // A sign or a second decimal point begins another value under the same
          // code: "1.2.3" is 1.2 then .3. A quote or backtick starts a string.
          // The rest mean nothing.
          finishNumber();
          state.pendingNegative = false;
          if ( state.symbols.size() < state.numbers.size() ) emitCompound();
          state.expressionMode = GGG::Encoding;
          parseEncoding( _char );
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
          state.pendingNegative = false;     // V-,K is 1: the sign signed nothing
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
          state.pendingNegative = false;
          if ( state.symbols.size() >= state.numbers.size() ) {
            if ( state.tokenEnded ) {
              state.tokenEnded = false;
              resetEncoding();
              return true;
            }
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
        if ( _char == GGG::Subscript && opensSubscript( state.refSub, state.refSub.size() ) ) state.refDepth++;
        else if ( _char == GGG::SubscriptEnd ) state.refDepth--;
        state.refSub += _char;
        return;
      }
      bool isNameChar =
        ( _char >= 'a' && _char <= 'z' ) || ( _char >= 'A' && _char <= 'Z' ) ||
        ( _char >= '0' && _char <= '9' ) || _char == '_';
      if ( isNameChar && !state.refOffset ) {
        state.argBuffer += _char;
        return;
      }
      if ( _char == GGG::At && !state.refOffset ) {  // '@' -> offset reference ($x@[...])
        state.refOffset = true;
        return;
      }
      if ( _char == GGG::Subscript ) {       // '[' -> capture subscript
        state.refHasSub = true;
        state.refInSub = true;
        return;
      }
      finishReference();
      parseEncoding( _char );                // a terminator, or the next value ($r$i, $r-1)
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
      if ( !hold( sizeof( typename MachineStateT<T>::PendingReference ) ) ) return;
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
      return reg ? reg : registers->getByIndex( indexFromName( name ) );
    }

    // The index an all-digits name stands for, or -1. One too long to be an
    // index is no index either.
    static Index indexFromName( const String & name ) {
      if ( name.empty() || name.size() > 9 ) return -1;
      Index index = 0;
      for ( char c : name ) {
        if ( c < '0' || c > '9' ) return -1;
        index = index * 10 + ( c - '0' );
      }
      return index;
    }

    // Put one value a program gives in a cell of a matrix of text; nullptr is a
    // number. Answers why it can't be, leaving the cell as it was, or nullptr.
    // A cell outside the matrix is passed over, as a number is.
    const char * writeText( MatrixBaseT<T> * reg, Index index, const String * value ) {
      const String * held = reg->readText( index );
      if ( !held ) return nullptr;
      if ( !value ) return TextFails::NotText;
      const size_t bytes = value->size(), before = held->size();
      if ( reg->longestText() && bytes > (size_t) reg->longestText() ) return TextFails::TooLong;
      if ( !meter.spendText( bytes ) ) return nullptr;
      if ( bytes > before && !reg->charge.add( memory, MemoryPool::Matrix, bytes - before ) )
        return TextFails::OutOfMemory;
      reg->writeText( *value, index );
      if ( bytes < before ) reg->charge.giveBack( before - bytes );
      return nullptr;
    }

    // Report what writeText() answered. Too little memory stops the run, as it
    // does for any buffer.
    void failText( const char * why ) {
      if ( why == TextFails::OutOfMemory ) abortRun( (Int) GGGFail::LimitExceeded, why );
      else outputFail( (Int) GGGFail::LimitExceeded, why );
    }

    // Hand fn every value a reference yields, as Solve.solveReference does in
    // the TS reference: a bare $name reads the whole register, $name[sub] the
    // value of every cell sub names, and $name@[sub] those cells' flat offsets.
    // An unknown register yields nothing. The cells of a matrix of text go to
    // `text` instead; without it they yield nothing, as only a number will do.
    template <class F>
    void forEachReferenceValue( const String & name, bool hasSub, bool offset, const String & sub, F fn ) {
      forEachReferenceValue( name, hasSub, offset, sub, fn, []( const String & ) {} );
    }

    template <class F, class TextF>
    void forEachReferenceValue( const String & name, bool hasSub, bool offset, const String & sub, F fn, TextF text ) {
      MatrixBaseT<T> * reg = resolveRegisterByName( name );
      if ( !reg ) return;
      const auto readText = [&]( Index at ) {
        const String * value = reg->readText( at );
        if ( !value ) return;
        if ( meter.spendText( value->size() ) ) text( *value );
        else stopSolving();
      };
      const auto readAll = [&]() {
        Index n = reg->sizeScalar();
        const bool texts = reg->holdsText();
        for ( Index i = 0; i < n && spend(); i++ ) {
          if ( texts ) readText( i );
          else fn( reg->readScalarFloat( i, 0 ) );
        }
      };
      if ( !hasSub || sub.empty() ) {
        readAll();
        return;
      }
      if ( state.solveDepth >= maxNesting ) {
        stopSolving();
        return;
      }
      state.solveDepth++;
      const bool named = forEachSubscriptCell( reg, sub, [&]( Number at ) {
        if ( offset ) {
          fn( at );
          return;
        }
        // Skips an unusable / out-of-range read (mirrors Solve.isUsable). The
        // guard is written as !( at >= 0 ) so it rejects a NaN index -- which
        // compares false against everything -- without naming NaN.
        if ( !( at >= 0 ) ) return;
        if ( reg->holdsText() ) {
          readText( (Index) at );
          return;
        }
        Number val;
        if ( reg->readScalarChecked( (Index) at, val ) ) fn( val );
      } );
      state.solveDepth--;
      // A subscript with no value in it ("$r[]", "$r[,]") names nothing in
      // particular: the whole register, as in TS.
      if ( !named && !overLimit() ) readAll();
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
        // Twice: a vector holds its old and new storage while it grows.
        if ( hold( 2 * sizeof( axis ) ) ) out.push_back( axis );
        return;
      }
      if ( source[field] < 0 ) {
        expandAxisFields( axis, field + 1, source, slots, out );
        return;
      }
      for ( Number v : slots[ source[field] ] ) {
        if ( !spend() ) return;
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

    // Whether the '[' at `at` opens a reference's subscript ("$i[", "$i@[").
    // Any other '[' means nothing, so no ']' closes it.
    static bool opensSubscript( const String & text, size_t at ) {
      if ( at && text[ at - 1 ] == GGG::At ) at--;
      while ( at && isReferenceNameChar( text[ at - 1 ] ) ) at--;
      return at && text[ at - 1 ] == GGG::Reference;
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
      bool ended = false;              // just after a hex list, complete by itself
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
        // A sign or a point alone ("1,-") is no value, so no segment.
        if ( seen && !( axes.empty() && slots.empty() && symbols.empty() ) ) {
          // A '|' with nothing after it adds no axis, as in TS: [1|] is [1].
          if ( axes.empty() || !slots.empty() || !symbols.empty() ) flushAxis();
          segs.push_back( axes );
        }
        axes.clear();
        slots.clear();
        symbols.clear();
        blanks.clear();
        seen = false;
      };
      // Make room for a value: one straight after another ("1K", "$i$j") starts
      // a segment of its own, as it starts a new value outside a subscript.
      auto separate = [&]() {
        flushNumber();
        if ( !slots.empty() && symbols.size() < slots.size() ) flushSegment();
      };
      // Add a constant, taking the bare sign written before it ("-K").
      auto pushValue = [&]( Number v ) {
        const bool negative = num == "-";
        if ( num == "-" || num == "+" ) num.clear();
        separate();
        slots.push_back( std::vector<Number>{ negative ? -v : v } );
        blanks.push_back( false );
        seen = true;
      };
      const size_t n = sub.size();
      for ( size_t i = 0; i < n; i++ ) {
        const char c = sub[i];
        const uint8_t byte = (uint8_t) c;
        const bool afterList = ended;
        ended = false;
        // Whatever the list left open ends too, unless a symbol goes on with it.
        if ( afterList && c != GGG::NextAxis && c != GGG::Range && c != GGG::Uninclusive && c != '<'
          && c != GGG::Count && c != GGG::Multiplier ) flushSegment();
        if ( exponentOpen( num ) && !numberContinues( num, c ) ) {
          // No exponent after all, and a letter means nothing here.
          const char last = num.back();
          separate();
          if ( last == '-' || last == '+' ) num = last;
        }
        if ( c == GGG::Reference ) {
          separate();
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
              if ( sub[j] == GGG::Subscript && opensSubscript( sub, j ) ) depth++;
              else if ( sub[j] == GGG::SubscriptEnd ) depth--;
              inner += sub[j];
            }
          }
          std::vector<Number> values;
          forEachReferenceValue( name, hasSub, offset, inner,
            [&]( Number v ) { if ( hold( 2 * sizeof( Number ) ) ) values.push_back( v ); } );
          slots.push_back( values );
          blanks.push_back( false );
          seen = true;
          i = j - 1;
        } else if ( ( num == "0" || num == "-0" || num == "+0" ) && isHexPrefix( c ) ) {
          // A hex number, or a list of them, each group a value of its own.
          const bool negative = num[0] == '-';
          const Char prefix = toupper( c );
          const bool norm = prefix == HexNorm1 || prefix == HexNorm2;
          const int digits = prefix == HexNumber ? 0
            : ( prefix == HexList2 || prefix == HexNorm2 ) ? 2 : 1;
          num.clear();
          long accum = 0;
          Number whole = Number( 0 );
          int count = 0;
          for ( int d; i + 1 < n && ( d = hexDigitOf( sub[i + 1] ) ) >= 0; i++ ) {
            if ( prefix == HexNumber ) {
              whole = whole * Number( 16 ) + Number( d );
              count = 1;
              continue;
            }
            accum = accum * 16 + d;
            if ( ++count < digits ) continue;
            const Number v = norm ? NumberOps<Number>::ratio( accum, digits == 2 ? 255 : 15 ) : Number( accum );
            pushValue( negative ? -v : v );
            flushSegment();
            accum = 0;
            count = 0;
          }
          if ( prefix == HexNumber && count ) pushValue( negative ? -whole : whole );
          else ended = true;
        } else if ( !num.empty() && num != "-" && num != "+" && numberContinues( num, c ) ) {
          num += c;
        } else if ( isNumberStart( c ) ) {
          // A digit or point goes on from a bare sign; anything else is a new number.
          if ( !( ( num == "-" || num == "+" ) && c != '-' && c != '+' ) ) {
            separate();
          }
          num += c;
          seen = true;
        } else if ( isUnitaryAscii( c ) ) {
          const Char cased = CasedString( c );
          pushValue( Number( cased == GGG::EncodedOne ? 1 : cased == EncodedZero ? 0 : -1 ) );
        } else if ( byte >= 0xC0 ) {
          // A character outside ASCII: a constant, or its own code point.
          const int extra = byte >= 0xF0 ? 3 : byte >= 0xE0 ? 2 : 1;
          uint32_t point = byte & ( 0x3F >> extra );
          int k = 0;
          while ( k < extra && i + 1 < n && ( (uint8_t) sub[i + 1] & 0xC0 ) == 0x80 ) {
            point = ( point << 6 ) | ( (uint8_t) sub[++i] & 0x3F );
            k++;
          }
          if ( k == extra ) {
            Number v;
            pushValue( unitaryValue( point, v ) ? v : Number( (int) point ) );
          }
        } else if ( c == GGG::Comma ) {
          flushSegment();
        } else if ( afterList && ( c == GGG::NextAxis || c == GGG::Range || c == GGG::Uninclusive || c == '<'
                    || c == GGG::Count || c == GGG::Multiplier ) ) {
          // The symbol only separates, as after a list outside a subscript.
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
        else {
          // Anything else only separates values.
          separate();
        }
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
        expansion.fuel = &state.fuel;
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
    // names no cell. False if the subscript has no segment at all. Mirrors
    // Solve.subscriptOffsets (ts/ggg/Solve.ts).
    template <class F>
    bool forEachSubscriptCell( MatrixBaseT<T> * reg, const String & sub, F fn ) {
      const Number size = (Number) reg->sizeScalar();
      auto segments = parseSubscriptSegments( sub );
      for ( auto & axes : segments ) {
        if ( overLimit() ) return true;
        if ( axes.size() > (size_t) maxNesting ) {
          stopSolving();
          return true;
        }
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
            expansion.fuel = &state.fuel;
            while ( expansion.next( v ) ) {
              if ( v >= 0 && v < size ) fn( v );
            }
          }
        }
      }
      return !segments.empty();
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
        if ( state.hexDigitCount == 0 ) {
          state.hexNumber = state.hexNumber * Number( 16 ) + Number( digit );
          state.hexDigit = 1;
        } else if ( state.hexDigit < 7 ) {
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
          pushCompoundNumber( state.hexNegative ? -value : value );
          state.hexDigit = 0;
          state.hexAccum = 0;
          finishCompound();
        }
      } else {
        // Anything else ends the number and is read in its own right, as after
        // a decimal one: 0XF-1 is 15 then -1, 0H80K is .5 then 1.
        const bool list = state.hexDigitCount > 0;
        finishCompound();
        state.hexDigit = 0;
        state.hexAccum = 0;
        if ( list ) state.tokenEnded = true;
        state.expressionMode = GGG::Encoding;
        parseEncoding( _char );
      }
    }

    void finishNumber() {
      if ( state.dataMode == HexNumber && state.hexDigit > 0 && state.hexDigitCount == 0 ) {
        const Number value = state.hexNumber;
        state.hexNumber = Number( 0 );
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
          // It is no part of the hex list or string before it, so a symbol after
          // it starts a range from a blank: V0GA+:2 is 0,1,2.
          state.tokenEnded = false;
          return;
        }
        const char *begin = buf.c_str();
        char *end = nullptr;
        const Number parsed = NumberOps<Number>::parse( begin, &end );
        if ( end != begin ) {
          pushCompoundNumber( parsed );
        } else {
          // A lone point means nothing and only separates: K.|3 is 1,3.
          if ( state.symbols.size() < state.numbers.size() ) emitCompound();
          state.tokenEnded = false;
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
        expansion.fuel = &state.fuel;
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
                               [&]( Number v ) { dataAppend( v ); },
                               [&]( const String & v ) { dataAppend( v ); } );
        return;
      }
      std::vector<std::vector<Number>> slots;
      for ( Number v : state.numbers ) slots.push_back( std::vector<Number>{ v } );
      for ( const auto & ref : state.refs ) {
        std::vector<Number> & values = slots[ ref.at ];
        values.clear();
        forEachReferenceValue( ref.name, ref.hasSub, ref.offset, ref.sub,
                               [&]( Number v ) { if ( hold( 2 * sizeof( Number ) ) ) values.push_back( v ); } );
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
      if ( axes.size() > (size_t) maxNesting ) stopSolving();
      else emitAxes( axes, axes.size() - 1, Number( 0 ) );
    }

    // Walk register-less axes from the last down to axis 0, appending the sum of
    // one value from each (Solve.solveRangeAxes with no register). Stops, and
    // returns false, once skipData ends the argument.
    bool emitAxes( const SubscriptSegment & axes, size_t k, Number offset ) {
      Number v;
      for ( auto & axis : axes[k] ) {
        // Setting up an axis is work too, even one that turns out empty.
        if ( !spend() ) return false;
        CompoundExpansionT<T> expansion( AxisAlternatives{ axis } );
        expansion.fuel = &state.fuel;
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
      if ( state.expressionMode == GGG::Data && state.dataMode == GGG::StringToEOL ) {
        // A backtick string ends with its line.
        const String text = state.argBuffer;
        state.argBuffer.clear();
        emitCompound();
        dataAppend( text );
      } else {
        finishCompound();
      }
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


    // Finish the line's command: at its ";" or, with no comment, at its end.
    // Only once: after a comment there is nothing left for the line's end to do.
    void finishCommand() {
      splitOpenExponent();
      finishArg();
      if ( resetRequested ) {
        // The machine is about to be cleared: don't start anything new.
      } else if ( state.fault ) {
        failLine();
      } else if ( command ) {
        if ( meter.over() ) stopWork();
        else if ( overLimit() ) abortRun( (Int) GGGFail::LimitExceeded, "too many values" );
        else {
          command->hookFinish();
          // The command itself ran out part way.
          if ( state.fault && !resetRequested ) failLine();
          else if ( meter.over() ) stopWork();
        }
      }
      endCommand();
      state.lineMode = GGG::Skip;
    }

    // Let the running command go, and what it kept of the line with it.
    void endCommand() {
      if ( command ) {
        command->hookDone();
        freeAll( command->string );
      }
      command = nullptr;
    }

    // Report the line's fault, once.
    void failLine() {
      const char *why = state.fault;
      state.fault = nullptr;
      #if GGGTX_ENABLE
      state.captureLine = false;
      // Part of a body: the block is refused, not run without its end.
      if ( !frames.empty() && frames.back()->drop() ) {
        outputFail( (Int) GGGFail::LimitExceeded, why );
        return;
      }
      #endif
      abortRun( (Int) GGGFail::LimitExceeded, why );
    }

    // Whether the character about to be read is kept in some buffer.
    bool takesText() const {
      #if GGGTX_ENABLE
      if ( state.recording && !frames.empty() ) return true;
      #endif
      return state.lineMode != GGG::Skip && state.lineMode != GGG::Comment;
    }

    // Stop the run: drop the queued work, close any open block, and report why.
    // For a limit gone past mid-line. Lines the host sends after it still run.
    void abortRun( Int code, const char *comment = nullptr ) {
      #if GGGTX_ENABLE
      pending.clear();
      chargeQueue();
      clearFrames();
      #endif
      outputFail( code, comment );
    }

    void finishString() {
      finishArg();
      if ( command ) {
        command->hookString();
      }
      resetLine();
    }

    void finishLine() {
      if ( state.lineMode != GGG::Skip || command ) finishCommand();
      else if ( state.fault ) failLine();
      #if GGGTX_ENABLE
      // Commit a captured body line to the top frame (gate decided Capture).
      if ( state.captureLine && !frames.empty() ) {
        if ( !frames.back()->captureLine( memory, trimSource( state.line ) ) ) {
          frames.back()->drop();
          outputFail( (Int) GGGFail::LimitExceeded, "out of memory" );
        }
      }
      #endif
      resetLine();
      #if GGGTX_ENABLE
      if ( !resetRequested ) drainPending();
      if ( !draining ) {
        stopWork();                  // if nothing after it has said so
        renewWork();
      }
      #else
      renewWork();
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
      state.hexNumber = Number( 0 );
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
      state.dataMode = GGG::StringToEOL;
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

      // Nothing reads the values of a line that isn't run: don't solve them.
      if ( !command ) {
        state.skipData = true;
        return;
      }

      // Universal request id: a trailing O<id> tags the command's return. O is
      // reserved for this -- no command uses O as an arg code. Its first value
      // is the id, as in TS.
      if ( state.code == GGG::Okay ) {
        requestId = toInteger<Int>( NumberOps<Number>::floor( value ) );
        state.skipData = true;
        return;
      }

      if ( limits.maxValues && ++state.values > limits.maxValues ) stopSolving();
      if ( overLimit() ) {
        state.skipData = true;
        return;
      }

      // Some commands keep their values until the line ends.
      // P and S are lists of any length that every buffer command keeps.
      const size_t kept = command->keeps ? command->keeps
        : state.code == GGG::Offset || state.code == GGG::Size ? 2 * sizeof( Number ) : 0;
      if ( kept && !hold( kept ) ) {
        state.skipData = true;
        return;
      }

      {
        command->code = state.code;
        command->number = value;
        command->hookNumber();
      }
    }

    void dataAppend( String value ) {
      if ( state.skipData ) {
        return;
      }

      if ( command && hold( 2 * ( value.size() + sizeof( String ) ) ) ) {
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
        startSolving();
        // Only a whole number names a command: P10.7 is not P10.
        const Int commandNumber = toInteger<Int>( number );
        String commandName( 1, state.code );
        commandName += Number( commandNumber ) == number
          ? std::to_string( commandNumber ) : NumberOps<Number>::format( number );

        // An O-prefixed "command" is a return line echoed back as input (OK,
        // O7, OZ, OK F6 ...). Skip the whole line so its trailing args (e.g.
        // F6) are not re-parsed as commands, and no block captures it -- mirrors
        // the TS isBlankCommand suppression.
        if ( state.code == GGG::Okay ) {
          command = nullptr;
          state.lineMode = GGG::Skip;
          return;
        }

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
      if ( matrix->machineCreated ) made.push_back( matrix );
    }

    // Put `matrix` in place of `old`, both program-made, and delete `old`.
    void replaceMade( MatrixBaseT<T> * old, MatrixBaseT<T> * matrix ) {
      registers->replace( old->index, matrix );
      std::replace( made.begin(), made.end(), old, matrix );
      old->release();
      delete old;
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

    void clearFrames() {
      while ( !frames.empty() ) popFrame();
    }

    // Resolve a procedure body by name, optionally creating it. Bodies live in
    // the T-owned `procedures` list, addressable by name (L) or index (R).
    // Resolve a procedure the way R addresses any register: by name, or by a
    // numeric string falling back to an index. Same shape as
    // resolveRegisterByName above, which does this for matrices.
    TProcedure * resolveProcedure( const String & ref ) {
      if ( ref.empty() ) return nullptr;
      TProcedure * reg = procedures->getByName( ref );
      return reg ? reg : procedures->getByIndex( indexFromName( ref ) );
    }

    TProcedure * getProcedure( const String & name, bool create ) {
      TProcedure * reg = procedures->getByName( name );
      if ( !reg && create ) {
        reg = new TProcedure();
        // Null when there is no memory for one more.
        if ( !reg->charge.add( memory, MemoryPool::Procedure, MemoryPerObject + name.size() ) ) {
          delete reg;
          return nullptr;
        }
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
      if ( !memory.fits( MemoryPool::Work, sizeof( AsyncProcedure ) + name.size() ) ) {
        outputFail( (Int) GGGFail::LimitExceeded, "out of memory" );
        return false;
      }
      AsyncProcedure entry;
      entry.id = ++scheduled;
      entry.name = name;
      entry.body = body;
      entry.interval = interval;
      entry.remaining = count;
      schedule.push_back( entry );
      chargeQueue();
      return true;
    }

    void cancelProcedure( const String & name ) {
      for ( size_t i = 0; i < schedule.size(); ) {
        if ( schedule[i].name == name ) schedule.erase( schedule.begin() + i );
        else i++;
      }
      chargeQueue();
    }

    // Bring the queue's charge in line with what is queued and scheduled.
    // Whatever adds to either checks first that it fits.
    void chargeQueue() {
      size_t bytes = pending.size() * MemoryPerQueued;
      for ( const auto & entry : schedule ) bytes += sizeof( AsyncProcedure ) + entry.name.size();
      if ( bytes == queueCharge.size() ) return;
      queueCharge.clear();
      queueCharge.add( memory, MemoryPool::Work, bytes );
    }

    // A wait too long for the clock ends at the clock's end, not back near 0.
    static unsigned long dueAfter( unsigned long now, unsigned long interval ) {
      const unsigned long end = std::numeric_limits<unsigned long>::max();
      return interval > end - now ? end : now + interval;
    }

    // Fire every procedure whose interval has elapsed and drain their bodies.
    // Each fires AT MOST ONCE per poll: after a long gap the next deadline is
    // rebased on `now` rather than catching up, so a late host cannot trigger a
    // burst of queued bodies. Returns how many fired.
    Index poll( unsigned long now ) {
      Busy running( *this );
      renewWork();
      Index fired = 0;
      // Iterate over a copy of the ids: a body may reschedule or cancel. An entry
      // it replaced has another id, and waits for the next poll like any new one.
      std::vector<unsigned long> ids;
      for ( const auto & entry : schedule ) ids.push_back( entry.id );

      for ( const unsigned long id : ids ) {
        if ( meter.over() ) break;
        AsyncProcedure * entry = nullptr;
        for ( auto & candidate : schedule ) {
          if ( candidate.id == id ) { entry = &candidate; break; }
        }
        if ( !entry ) continue;
        const String name = entry->name;

        if ( !entry->started ) {
          // First sight: the schedule starts from the host's clock.
          entry->started = true;
          entry->nextDue = dueAfter( now, entry->interval );
          if ( entry->interval > 0 ) continue;
        }
        if ( now < entry->nextDue ) continue;

        TProcedure * body = entry->body;
        if ( !body ) { cancelProcedure( name ); continue; }

        entry->nextDue = dueAfter( now, entry->interval );
        const bool done = ( entry->remaining > 0 && --entry->remaining <= 0 );
        if ( done ) cancelProcedure( name );

        enqueueLines( body->lines );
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
      if ( limits.maxQueue && pending.size() + lines.size() > (size_t) limits.maxQueue ) {
        outputFail( (Int) GGGFail::QueueOverflow );
        return false;
      }
      std::shared_ptr<BlockBody> body = newBody( lines, 0, lines.size() );
      if ( !body ) return false;
      BlockRef block = std::make_shared<Block>();
      block->body = body;
      return enqueueBlock( block );
    }

    // A copy of lines [from, to) to run. The copy lets the run go on, or start
    // over, if the procedure is redefined meanwhile. Fails the line and returns
    // null when there is no memory for it.
    std::shared_ptr<BlockBody> newBody( const std::vector<String> & lines, size_t from, size_t to ) {
      size_t bytes = MemoryPerObject;
      for ( size_t i = from; i < to; i++ ) bytes += lines[i].size() + MemoryPerLine;
      std::shared_ptr<BlockBody> body;
      if ( memory.fits( MemoryPool::Procedure, bytes ) ) {
        body = std::make_shared<BlockBody>();
        body->charge.add( memory, MemoryPool::Procedure, bytes );
        body->lines.assign( lines.begin() + from, lines.begin() + to );
      } else {
        abortRun( (Int) GGGFail::LimitExceeded, "out of memory" );
      }
      return body;
    }

    // Whether `count` more items fit the queue's memory; reports when not.
    bool queueFits( size_t count ) {
      // Items are gathered in one vector before they join the queue.
      if ( memory.fits( MemoryPool::Work, 2 * count * MemoryPerQueued ) ) return true;
      abortRun( (Int) GGGFail::LimitExceeded, "out of memory" );
      return false;
    }

    // Pay for running these lines `times` over. Even a line a jump passes over
    // has to be read.
    bool payForLines( const std::vector<String> & lines, size_t times ) {
      size_t length = 0;
      for ( const String & line : lines ) length += line.size() + 8;
      if ( meter.spendText( length * times ) ) return true;
      stopWork();
      return false;
    }

    bool enqueueBlock( const BlockRef & block ) {
      const size_t count = block->lines().size();
      if ( limits.maxQueue && (Int)( pending.size() + count ) > limits.maxQueue ) {
        outputFail( (Int) GGGFail::QueueOverflow );
        return false;
      }
      if ( !queueFits( count ) || !payForLines( block->lines(), 1 ) ) return false;
      std::vector<PendingItem> items;
      items.reserve( count );
      for ( size_t i = 0; i < count; i++ ) items.push_back( { false, block, i, {} } );
      pending.insert( pending.begin(), items.begin(), items.end() );
      chargeQueue();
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
      pending.erase( std::remove_if( pending.begin(), pending.end(),
        [&]( const PendingItem & item ) { return item.block == block; } ), pending.end() );
      if ( !enqueueBlock( block ) ) return false;
      if ( after ) {
        PendingItem check;
        check.isCallback = true;
        check.block = block;
        check.callback = after;
        pending.insert( pending.begin() + block->lines().size(), check );
        chargeQueue();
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
      // A pass's value is a number, which a matrix of text can't take.
      MatrixBaseT<T> * reg = hasReg ? iterRegister( regByName, regName, regIndex ) : nullptr;
      if ( reg && reg->holdsText() ) {
        failText( TextFails::NotText );
        return;
      }
      // Counted before anything is built: a long list of values times a long
      // body is far more than the queue would take.
      const size_t each = body.size() + ( hasReg ? 1 : 0 );
      const size_t total = pending.size() + values.size() * each;
      if ( limits.maxQueue && total > (size_t) limits.maxQueue ) {
        outputFail( (Int) GGGFail::LoopOverflow );
        return;
      }
      std::shared_ptr<BlockBody> shared = newBody( body, 0, body.size() );
      if ( !shared ) return;
      if ( !shared->charge.add( memory, MemoryPool::Procedure, regName.size() ) ) {
        abortRun( (Int) GGGFail::LimitExceeded, "out of memory" );
        return;
      }
      shared->iterRegister = regName;
      if ( !queueFits( values.size() * ( each + 1 ) ) ) return;
      if ( !payForLines( shared->lines, values.size() ) ) return;
      std::vector<PendingItem> items;
      items.reserve( values.size() * each );
      for ( Number v : values ) {
        if ( hasReg ) {
          items.push_back( { true, nullptr, 0, [this, v, regByName, shared, regIndex, regOffset]() {
            this->setIterRegister( regByName, shared->iterRegister, regIndex, v, regOffset );
          } } );
        }
        // Each pass is its own block, so a jump restarts only the pass it is
        // in and the pass keeps its value.
        BlockRef block = std::make_shared<Block>();
        block->body = shared;
        for ( size_t i = 0; i < body.size(); i++ ) items.push_back( { false, block, i, {} } );
      }
      pending.insert( pending.begin(), items.begin(), items.end() );
      chargeQueue();
    }

    MatrixBaseT<T> * iterRegister( bool byName, const String & name, Index index ) {
      return byName ? registers->getByName( name ) : registers->getByIndex( index );
    }

    // Write a scalar at a flat offset in the iteration register, addressable by
    // name or index. An on-demand register is sized through that offset.
    void setIterRegister( bool byName, const String & name, Index index, Number value,
                          Index offset = 0 ) {
      MatrixBaseT<T> * reg = iterRegister( byName, name, index );
      if ( !reg ) {
        // Held to the same limits as a buffer G30 makes. Registers are dense: a
        // new one by index takes the next index.
        const Index size = offset > 0 ? offset + 1 : 1;
        if ( limits.maxRegisterSize && size > limits.maxRegisterSize ) {
          abortRun( (Int) GGGFail::LimitExceeded, "buffer too large" );
          return;
        }
        if ( !byName && index != registers->count() ) {
          abortRun( (Int) GGGFail::BufferNotFound, "Buffer not found." );
          return;
        }
        if ( limits.maxRegisters && registers->count() >= limits.maxRegisters ) {
          abortRun( (Int) GGGFail::LimitExceeded, "too many buffers" );
          return;
        }
        if ( !work( size ) ) {
          stopWork();
          return;
        }
        MemoryCharge charge;
        if ( !charge.add( memory, MemoryPool::Matrix, matrixBytes( size, sizeof( Number ), name ) ) ) {
          abortRun( (Int) GGGFail::LimitExceeded, "out of memory" );
          return;
        }
        auto * m = new Matrix<Number, false, T>( { size } );
        if ( !m->allocate() ) {
          delete m;
          abortRun( (Int) GGGFail::LimitExceeded, "out of memory" );
          return;
        }
        m->machineCreated = true;
        m->charge.swap( charge );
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
      while ( !pending.empty() && !resetRequested ) {
        const bool free = pending.front().isCallback
          || ( !frames.empty() && frames.back()->free() );
        if ( !free && limits.maxQueue && ++processed > limits.maxQueue ) {
          // A block the dropped work left open would swallow the host's next lines.
          abortRun( (Int) GGGFail::QueueOverflow );
          break;
        }
        PendingItem item = pending.front();
        pending.pop_front();
        chargeQueue();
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

    // Whether the last output left its line unfinished.
    bool midLine = false;

    void output( String str ) {
      if ( !str.empty() ) midLine = str.back() != GGG::End;
      meter.spendText( str.size() );
      write( str );
    }

    void output( Char chr ) {
      midLine = chr != GGG::End;
      write( String( 1, chr ) );
    }

    void outputInteger( Int value ) {
      midLine = true;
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
      // A command that was stopped part way has not succeeded.
      if ( meter.over() ) return;
      output( GGG::Okay );
      outputOkayValue( requestId );
      output( GGG::End );
    }

    // Failure return: the same O<id> terminator plus an F<code> arg (and optional
    // comment). The presence of the F arg -- not the id -- is what signals failure.
    void outputFail( Int code, const char* comment = nullptr ) {
      // A command stopped part way leaves its line open. The status needs a
      // line of its own, or it reads as part of the data.
      if ( midLine ) output( GGG::End );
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
