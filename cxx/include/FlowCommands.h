#pragma once
#include "./Config.h"
#if GGGTX_ENABLE
#include "./Machine.h"
#include "./Format.h"

//
// Flow control: procedures via the command gate (mirrors ts/gggtx/gggtxCommands.ts).
//
//   T10 L"name"   define a procedure: open a capture frame
//   ...           following lines are stored as raw source until the matching T0
//   T0            end block: commit the body, pop the frame (T0 itself not saved)
//   T11 R"name"   run a procedure: re-enqueue its source lines
//   T20 L"x"      label a place in the running block
//   T21 R"x"      jump to it: restart the block and pass over lines to the label
//
// The capture frame carries a depth counter so a nested T10/T0 pair is captured
// as text rather than terminating the outer definition.
//

namespace ggg {

  // Command names the capture machinery recognises. Kept here next to the
  // commands; numeric suffixes match the TS gggtxCodes (T0 / T9 / T10 / T11).
  constexpr const char* FlowBlockEnd      = "T0";
  constexpr const char* FlowOtherwise     = "T1";
  constexpr const char* FlowConditional   = "T9";
  constexpr const char* FlowProcedureInit = "T10";
  constexpr const char* FlowAsyncExport   = "T12";
  constexpr const char* FlowProcedureRead = "T13";
  constexpr const char* FlowProcedureHeader = "T-10";
  constexpr const char* FlowProcedureLine = "T-13";
  constexpr const char* FlowLabel         = "T20";
  constexpr const char* FlowJump          = "T21";

  // Shared capture frame: buffers every command's raw source into `body`,
  // tracking nested block depth so an inner T0 does not close the outer frame.
  // At the matching T0 (depth 0) it runs onClose() and pops. Mirrors the TS
  // captureGate helper in gggtxCommands.ts.
  template <class T = DefaultTraits>
  class CaptureFrameT : public ControlFrameT<T> {
  public:
    int depth = 0;
    std::vector<String> body;
    MemoryCharge charge;             // what the body takes
    bool dropped = false;            // refused: read to its T0, then forgotten

    virtual void onClose( MachineT<T> & ) {}

    CommandDecision beforeCommand( MachineT<T> & m, const CommandViewT<T> & view ) override {
      if ( view.command == FlowBlockEnd ) {
        if ( depth == 0 ) {
          // Read members before popFrame deletes this. (A body with no room to
          // run stops the run, and that has deleted it already.)
          if ( !dropped ) onClose( m );
          m.popFrame();
          return CommandDecision::Skip;
        }
        depth--;
        return CommandDecision::Capture;
      }
      if ( view.command == FlowProcedureInit || view.command == FlowConditional ) {
        depth++;                     // nested opener: capture its matching T0 too
      }
      return CommandDecision::Capture;
    }

    bool captureLine( MemoryBudget & memory, const String & source ) override {
      if ( dropped ) return true;
      if ( !charge.add( memory, MemoryPool::Procedure, source.size() + MemoryPerLine ) ) return false;
      body.push_back( source );
      return true;
    }

    bool drop() override {
      dropped = true;
      std::vector<String>().swap( body );
      charge.clear();
      return true;
    }
  };
  using CaptureFrame = CaptureFrameT<>;

  // T10 body: commit the captured source into the procedure register on close.
  template <class T = DefaultTraits>
  class ProcedureCaptureFrameT : public CaptureFrameT<T> {
    using CaptureFrameT<T>::body;
    using CaptureFrameT<T>::charge;
  public:
    TProcedure * reg;
    ProcedureCaptureFrameT( TProcedure * _reg ) : reg( _reg ) {}
    void onClose( MachineT<T> & ) override {
      // The body moves into the procedure, and its memory with it.
      reg->lines.swap( body );
      reg->bodyCharge.swap( charge );
    }
  };
  using ProcedureCaptureFrame = ProcedureCaptureFrameT<>;

  // T9 body. Conditional mode: enqueue the captured source once, the lines
  // before a T1 (at the frame's own depth) if the condition held, the lines
  // after it if not. Iteration mode: enqueue the body once per value, writing
  // each into the selected offset of the iteration register first.
  template <class T = DefaultTraits>
  class ConditionalCaptureFrameT : public CaptureFrameT<T> {
    using CaptureFrameT<T>::body;
    using CaptureFrameT<T>::depth;
  public:
    bool iter = false;
    bool cond = false;
    bool hasSplit = false;
    size_t split = 0;
    std::vector<typename T::Number> values;
    MemoryCharge valuesCharge;
    bool hasReg = false;
    bool regByName = false;
    String regName;
    Index regIndex = 0;
    Index regOffset = 0;
    CommandDecision beforeCommand( MachineT<T> & m, const CommandViewT<T> & view ) override {
      if ( view.command == FlowOtherwise && depth == 0 ) {
        // A repeat has no otherwise, and a block only one.
        if ( iter || hasSplit ) return CommandDecision::Error;
        hasSplit = true;
        split = body.size();
        return CommandDecision::Skip;
      }
      return CaptureFrameT<T>::beforeCommand( m, view );
    }
    void onClose( MachineT<T> & m ) override {
      if ( iter ) {
        m.enqueueLoop( values, body, hasReg, regByName, regName, regIndex, regOffset );
        return;
      }
      const size_t at = hasSplit ? split : body.size();
      body.erase( cond ? body.begin() + at : body.begin(), cond ? body.end() : body.begin() + at );
      if ( !body.empty() ) m.enqueueLines( body );
    }
  };
  using ConditionalCaptureFrame = ConditionalCaptureFrameT<>;

  // The procedure an R selects. A number is only ever an index and a string is a
  // name first, so R0 is the first procedure even when another is named "0".
  struct ProcedureRef {
    String name;
    Index index = -1;

    void select( const String &value ) { name = value; index = -1; }
    template <typename N>
    void select( N value ) {
      name.clear();
      index = value == value ? toInteger<Index>( value ) : -1;   // NaN names nothing
    }
    void clear() { String().swap( name ); index = -1; }

    template <class T>
    TProcedure * find( MachineT<T> * machine ) const {
      return name.empty() ? machine->procedures->getByIndex( index ) : machine->resolveProcedure( name );
    }
  };

  // T10: define a procedure; opens a capture frame.
  template <class T = DefaultTraits>
  class ProcedureInitT : public CommandTypeT<T> {
  public:
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    ProcedureRef procRef;
    String procName;
    ProcedureInitT() {
      name = FlowProcedureInit;
      describe( "Define a procedure; capture following lines until T0" );
      addArg( GGG::Register, "procedure to (re)define (index or name)", "",
        ArgumentKind::Reference, (Int) EnumGroupIndex::ProcedureRegister );
      addArg( GGG::Alias, "name to give the procedure", "", ArgumentKind::String );
    }
    void hookDone() override { procRef.clear(); freeAll( procName ); }
    void hookCommand() override { procRef.clear(); procName.clear(); }
    void hookString() override {
      if ( code == GGG::Register ) procRef.select( string );      // R selects
      else if ( code == GGG::Alias ) procName = string;   // L only names
    }
    void hookNumber() override {
      if ( code == GGG::Register ) procRef.select( number );
    }
    void hookFinish() override {
      // Select with R if given, else by the name being assigned, so a bare
      // T10 L"p" still redefines "p" in place rather than stacking duplicates.
      TProcedure * reg = procRef.find( machine );
      if ( !reg ) reg = machine->getProcedure( procName, true );
      if ( !reg ) {
        refuse();
        return;
      }
      std::vector<String>().swap( reg->lines );   // redefine overwrites silently
      reg->bodyCharge.clear();
      if ( !procName.empty() && reg->name != procName ) {
        MemoryCharge renamed;
        if ( !renamed.add( machine->memory, MemoryPool::Procedure, MemoryPerObject + procName.size() ) ) {
          refuse();
          return;
        }
        reg->charge.swap( renamed );
        machine->procedures->setItemName( reg, procName );
      }
      machine->pushFrame( new ProcedureCaptureFrameT<T>( reg ) );
    }

  private:
    // No room for the procedure: fail, and pass over its body.
    void refuse() {
      auto * frame = new ProcedureCaptureFrameT<T>( nullptr );
      frame->drop();
      machine->pushFrame( frame );
      machine->outputFail( (Int) GGGFail::LimitExceeded, "out of memory" );
    }
  };
  using ProcedureInit = ProcedureInitT<>;

  // T0: end of block. A no-op when dispatched (the gate handles it inside a
  // capture frame); registered so a stray T0 and the D1 catalog stay clean.
  template <class T = DefaultTraits>
  class BlockEndT : public CommandTypeT<T> {
  public:
    using Base = CommandTypeT<T>;
    using Base::name; using Base::describe;

    BlockEndT() {
      name = FlowBlockEnd;
      describe( "End of block" );
    }
  };
  using BlockEnd = BlockEndT<>;

  // T1: otherwise. Inside a T9 conditional's block the frame splits there;
  // dispatched, it has no block to belong to and fails.
  template <class T = DefaultTraits>
  class OtherwiseT : public CommandTypeT<T> {
  public:
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::name; using Base::describe;

    OtherwiseT() {
      name = FlowOtherwise;
      describe( "Otherwise: inside a T9 conditional's block, the lines after it run when the condition doesn't hold" );
    }
    void hookFinish() override { machine->outputFail( (Int) GGGFail::StackError ); }
  };
  using Otherwise = OtherwiseT<>;

  // T9: the block combinator. With V it iterates the body once per value
  // (writing each into offset P of the R register so the body reads it as
  // $name/$index); otherwise it is a one-shot conditional (A = all truthy,
  // Y = any, N = none), its block split by a T1. The body is always captured
  // first (so nested blocks compose).
  template <class T = DefaultTraits>
  class ConditionalT : public CommandTypeT<T> {
  public:
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    bool hasA, hasY, hasN, allTruthy, anyTruthy, noneTruthy;
    std::vector<Number> iterValues;
    bool hasReg, regByName;
    String regName;
    Index regIndex;
    Index regOffset;
    ConditionalT() {
      name = FlowConditional;
      this->keeps = 2 * sizeof( Number );
      describe( "Block combinator: V iterates, A/Y/N run once if a condition holds, T1 starts otherwise" );
      addArg( 'A', "run if all values are truthy", "comma-list:data;one-or-more", ArgumentKind::Data );
      addArg( 'Y', "run if any value is truthy", "comma-list:data;one-or-more", ArgumentKind::Data );
      addArg( 'N', "run if no value is truthy", "comma-list:data;one-or-more", ArgumentKind::Data );
      addArg( GGG::Value, "iterate the body once per value", "comma-list:number;one-or-more", ArgumentKind::Number );
      addArg( GGG::Register, "iteration matrix register (name or index)", "",
        ArgumentKind::Reference, (Int) EnumGroupIndex::MatrixRegister );
      addArg( GGG::Offset, "scalar offset in the iteration register", "", ArgumentKind::Number );
    }
    void hookDone() override { freeAll( iterValues, regName ); }
    void hookCommand() override {
      hasA = false; hasY = false; hasN = false; allTruthy = true; anyTruthy = false; noneTruthy = true;
      iterValues.clear(); hasReg = false; regByName = false; regName.clear();
      regIndex = 0; regOffset = 0;
    }
    // Fold one value into the condition; false if the code isn't one of its.
    // Every number but 0 is truthy, and every text but the empty one.
    bool test( bool truthy ) {
      if ( code == 'A' ) { hasA = true; allTruthy = allTruthy && truthy; }
      else if ( code == 'Y' ) { hasY = true; anyTruthy = anyTruthy || truthy; }
      else if ( code == 'N' ) { hasN = true; noneTruthy = noneTruthy && !truthy; }
      else return false;
      return true;
    }
    void hookNumber() override {
      if ( test( number != 0 ) ) return;
      if ( code == GGG::Value ) { iterValues.push_back( number ); }
      else if ( code == GGG::Register ) { hasReg = true; regByName = false; regIndex = refIndex( number ); }
      else if ( code == GGG::Offset ) { regOffset = argIndex( number ); }
    }
    void hookString() override {
      if ( code == GGG::Register ) { hasReg = true; regByName = true; regName = string; }
      else test( !string.empty() );
    }
    void hookFinish() override {
      auto * frame = new ConditionalCaptureFrameT<T>();
      if ( !iterValues.empty() ) {
        if ( !frame->valuesCharge.add( machine->memory, MemoryPool::Work,
            iterValues.capacity() * sizeof( Number ) + regName.size() ) ) {
          frame->drop();
          machine->pushFrame( frame );
          machine->outputFail( (Int) GGGFail::LimitExceeded, "out of memory" );
          return;
        }
        frame->iter = true;
        frame->values.swap( iterValues );
        frame->hasReg = hasReg;
        frame->regByName = regByName;
        frame->regName = regName;
        frame->regIndex = regIndex;
        frame->regOffset = regOffset;
      } else {
        bool cond = true;
        if ( hasA ) cond = cond && allTruthy;
        if ( hasY ) cond = cond && anyTruthy;
        if ( hasN ) cond = cond && noneTruthy;
        if ( !hasA && !hasY && !hasN ) cond = false;    // no condition -> skip
        frame->cond = cond;
      }
      machine->pushFrame( frame );
    }
  };
  using Conditional = ConditionalT<>;

  // --- Labels and jumps (T20 / T21) -------------------------------------
  //
  // Both live inside a block: a procedure run, the half of a conditional that
  // ran, one iteration pass, one async fire. T20 L"x" marks a place; T21 R"x"
  // restarts the block and passes over its lines up to the first T20 L"x" at
  // the block's own depth, then carries on from there. One rule covers jumping
  // back and jumping ahead. Only depth-0 labels match, so a jump can never land
  // inside a nested block. At the top level there is no block -- the stream
  // keeps no lines to search -- so both fail. Mirrors ts/gggtx/gggtxCommands.ts.

  // The frame T21 leaves on the stack while the restarted block replays.
  // Everything is passed over except a T20 at depth 0, which runs so its own
  // hookFinish can compare names with the real parser (the gate only sees the
  // command). Passed-over lines are free against the work budget. `alive` lets
  // the end-of-block check tell whether this frame still exists without
  // holding a pointer that may have been freed.
  template <class T = DefaultTraits>
  class SeekFrameT : public ControlFrameT<T> {
  public:
    String label;
    int depth = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool>( true );
    SeekFrameT( const String & _label ) : label( _label ) {}
    ~SeekFrameT() override { *alive = false; }
    bool free() const override { return true; }
    bool seeksLabel( const String & name ) const override { return name == label; }
    CommandDecision beforeCommand( MachineT<T> &, const CommandViewT<T> & view ) override {
      if ( view.command == FlowBlockEnd ) {
        if ( depth ) depth--;
        return CommandDecision::Skip;
      }
      if ( view.command == FlowProcedureInit || view.command == FlowConditional ) {
        depth++;
        return CommandDecision::Skip;
      }
      if ( view.command == FlowLabel && depth == 0 ) return CommandDecision::Run;
      return CommandDecision::Skip;
    }
  };
  using SeekFrame = SeekFrameT<>;

  // T20: a label. Run normally it only checks it is inside a block; run during
  // a seek it ends the seek when its name is the one sought.
  template <class T = DefaultTraits>
  class LabelT : public CommandTypeT<T> {
  public:
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::name;
    using Base::describe; using Base::addArg;

    String label;
    bool hasLabel = false;
    LabelT() {
      name = FlowLabel;
      describe( "Label: a place in the running block that T21 can jump to" );
      addArg( GGG::Alias, "label name", "", ArgumentKind::String );
    }
    void hookDone() override { freeAll( label ); }
    void hookCommand() override { label.clear(); hasLabel = false; }
    void hookString() override { if ( code == GGG::Alias ) { label = string; hasLabel = true; } }
    void hookNumber() override {
      if ( code == GGG::Alias ) { label = std::to_string( toInteger<long>( number ) ); hasLabel = true; }
    }
    void hookFinish() override {
      if ( !machine->currentBlock ) {
        machine->outputFail( (Int) GGGFail::StackError );
        return;
      }
      if ( hasLabel && !machine->frames.empty() && machine->frames.back()->seeksLabel( label ) ) {
        machine->popFrame();
      }
    }
  };
  using Label = LabelT<>;

  // T21: jump to a label in the running block. A/Y/N make it conditional, as
  // on T9; with no condition it always jumps.
  template <class T = DefaultTraits>
  class JumpT : public CommandTypeT<T> {
  public:
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::name;
    using Base::describe; using Base::addArg;

    String label;
    bool hasLabel, allTruthy, anyTruthy, noneTruthy, hasY;
    JumpT() {
      name = FlowJump;
      describe( "Jump to a label in the running block; A/Y/N make it conditional" );
      addArg( GGG::Register, "label to jump to" );
      addArg( 'A', "only if all values are truthy", "comma-list:data;one-or-more", ArgumentKind::Data );
      addArg( 'Y', "only if any value is truthy", "comma-list:data;one-or-more", ArgumentKind::Data );
      addArg( 'N', "only if no value is truthy", "comma-list:data;one-or-more", ArgumentKind::Data );
    }
    void hookDone() override { freeAll( label ); }
    void hookCommand() override {
      label.clear(); hasLabel = false;
      allTruthy = true; anyTruthy = false; noneTruthy = true; hasY = false;
    }
    void hookString() override {
      if ( code == GGG::Register ) { label = string; hasLabel = true; }
      else test( !string.empty() );
    }
    // Fold one value into the condition, as T9 does.
    void test( bool truthy ) {
      if ( code == 'A' ) allTruthy = allTruthy && truthy;
      else if ( code == 'Y' ) { hasY = true; anyTruthy = anyTruthy || truthy; }
      else if ( code == 'N' ) noneTruthy = noneTruthy && !truthy;
    }
    void hookNumber() override {
      test( number != 0 );
      if ( code == GGG::Register ) { label = std::to_string( toInteger<long>( number ) ); hasLabel = true; }
    }
    void hookFinish() override {
      MachineT<T> * m = machine;
      if ( !m->currentBlock ) {
        m->outputFail( (Int) GGGFail::StackError );
        return;
      }
      const bool holds = allTruthy && ( !hasY || anyTruthy ) && noneTruthy;
      if ( !holds ) return;
      if ( !hasLabel ) {
        m->outputFail( (Int) GGGFail::LabelNotFound );
        return;
      }
      auto * frame = new SeekFrameT<T>( label );
      std::shared_ptr<bool> alive = frame->alive;
      // Runs once the restarted block has replayed. A seek still on the stack
      // never met its label.
      auto notFound = [m, frame, alive]() {
        if ( !*alive ) return;
        for ( size_t i = 0; i < m->frames.size(); i++ ) {
          if ( m->frames[i] == frame ) {
            delete frame;
            m->frames.erase( m->frames.begin() + i );
            break;
          }
        }
        m->outputFail( (Int) GGGFail::LabelNotFound );
      };
      if ( m->restartBlock( notFound ) ) m->pushFrame( frame );
      else delete frame;
    }
  };
  using Jump = JumpT<>;

  // T11: run a procedure by name; re-enqueues its captured source lines.
  // T12: export a procedure as asynchronous. The body is not run here -- it is
  // handed to the machine's schedule and the HOST runs it by calling poll().
  // That is how the language gets unbounded repetition without owning a loop.
  template <class T = DefaultTraits>
  class AsyncExportT : public CommandTypeT<T> {
  public:
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    ProcedureRef procRef;
    Number interval;
    long count;
    AsyncExportT() {
      name = "T12";
      describe( "Export a procedure to run asynchronously on the host's schedule" );
      addArg( GGG::Register, "procedure to export (index or name)", "",
        ArgumentKind::Reference, (Int) EnumGroupIndex::ProcedureRegister );
      addArg( GGG::Size, "interval in milliseconds", "", ArgumentKind::Number );
      addArg( GGG::Repeat, "run count; omit for unbounded, 0 cancels", "", ArgumentKind::Number );
    }
    void hookDone() override { procRef.clear(); }
    void hookCommand() override { procRef.clear(); interval = 0; count = -1; }
    void hookString() override { if ( code == GGG::Register ) procRef.select( string ); }
    void hookNumber() override {
      if ( code == GGG::Register ) procRef.select( number );
      else if ( code == GGG::Size ) interval = number;
      else if ( code == GGG::Repeat ) {
        // Rounded up, as TS counts a fraction down; nothing or less cancels.
        // More than an index holds, infinity included, never runs out.
        const Index whole = argIndex( number );
        if ( !( number > Number( 0 ) ) ) count = 0;
        else if ( whole == 0x3fffffff ) count = -1;
        else count = Number( whole ) < number ? whole + 1 : whole;
      }
    }
    void hookFinish() override {
      TProcedure * body = procRef.find( machine );
      if ( !body ) { machine->outputFail( (Int) GGGFail::ProcedureNotFound ); return; }
      // Key the schedule on the register's own identity, so cancel/reschedule
      // agree regardless of whether R addressed it by index or by name.
      // Part of a millisecond is still a wait, so it rounds up.
      unsigned long wait = toInteger<unsigned long>( interval );
      if ( Number( toInteger<int>( interval ) ) < interval && wait < 0x7fffffffUL ) wait++;
      machine->scheduleProcedure( body->name.empty() ? std::to_string( body->index ) : body->name, body,
        interval > Number( 0 ) ? wait : 0, count );
    }
  };
  using AsyncExport = AsyncExportT<>;

  template <class T = DefaultTraits>
  class ProcedureRunT : public CommandTypeT<T> {
  public:
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    ProcedureRef procRef;
    ProcedureRunT() {
      name = "T11";
      describe( "Run a procedure" );
      addArg( GGG::Register, "procedure to run (index or name)", "",
        ArgumentKind::Reference, (Int) EnumGroupIndex::ProcedureRegister );
    }
    void hookDone() override { procRef.clear(); }
    void hookCommand() override { procRef.clear(); }
    void hookString() override { if ( code == GGG::Register ) procRef.select( string ); }
    void hookNumber() override {
      if ( code == GGG::Register ) procRef.select( number );
    }
    void hookFinish() override {
      TProcedure * reg = procRef.find( machine );
      if ( reg ) machine->enqueueLines( reg->lines );
      else machine->outputFail( (Int) GGGFail::ProcedureNotFound );
    }
  };
  using ProcedureRun = ProcedureRunT<>;

  // T13: read a procedure back as data, never as commands. The reply is one
  // T-10 header (index, name, line count) and one T-13 record per body line,
  // the stored line in a backtick string (V, last, to end of line) so it needs
  // no escaping and cannot run when the reply is read. With no R, T13 lists
  // every procedure as a T-10 header alone. Mirrors ts/gggtx/gggtxCommands.ts.
  inline String procedureHeaderLine( TProcedure * reg ) {
    String line( FlowProcedureHeader );
    line += (Char) EndArgument;
    line += (Char) GGG::Register;
    line += std::to_string( (long) reg->index );
    if ( !reg->name.empty() ) {
      line += (Char) EndArgument;
      line += (Char) GGG::Alias;
      line += FormatString( reg->name );
    }
    line += (Char) EndArgument;
    line += (Char) GGG::Size;
    line += std::to_string( (long) reg->lines.size() );
    return line;
  }

  template <class T = DefaultTraits>
  class ProcedureReadT : public CommandTypeT<T> {
  public:
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::name;
    using Base::describe; using Base::addArg;

    ProcedureRef procRef;
    bool hasRef = false;
    ProcedureReadT() {
      name = FlowProcedureRead;
      describe( "Read a procedure back: a T-10 header and one T-13 line record per body line; no R lists them all" );
      addArg( GGG::Register, "procedure to read (index or name); omit to list all", "",
        ArgumentKind::Reference, (Int) EnumGroupIndex::ProcedureRegister );
      this->addResponse( FlowProcedureHeader, "Procedure header, one per procedure." );
      this->addResponse( FlowProcedureLine, "One stored body line, as data." );
      this->addResponse( "OK", "Procedure read." );

      #if GGGDX_ENABLE
      auto *header = new CommandTypeT<T>();
      header->name = FlowProcedureHeader;
      header->description = "Describes one procedure.";
      header->addArg( GGG::Register, "Procedure index.", "", ArgumentKind::Number );
      header->addArg( GGG::Alias, "Procedure name, when it has one.", "", ArgumentKind::String );
      header->addArg( GGG::Size, "Number of body lines.", "", ArgumentKind::Number );
      this->addRecord( header );

      auto *line = new CommandTypeT<T>();
      line->name = FlowProcedureLine;
      line->description = "One stored line of a procedure body, as data.";
      line->addArg( GGG::Offset, "Line index in the body, from 0.", "", ArgumentKind::Number );
      line->addArg( GGG::Value, "The stored line (comments and outer spaces removed), in a backtick string.", "", ArgumentKind::String );
      this->addRecord( line );
      #endif
    }
    void hookDone() override { procRef.clear(); }
    void hookCommand() override { procRef.clear(); hasRef = false; }
    void hookString() override { if ( code == GGG::Register ) { procRef.select( string ); hasRef = true; } }
    void hookNumber() override {
      if ( code == GGG::Register ) { procRef.select( number ); hasRef = true; }
    }
    void hookFinish() override {
      MachineT<T> * m = machine;
      if ( !hasRef ) {
        for ( Index i = 0; i < m->procedures->count(); i++ ) {
          TProcedure * reg = m->procedures->getByIndex( i );
          if ( !reg ) continue;
          m->output( procedureHeaderLine( reg ) );
          m->output( (Char) End );
        }
        m->outputOK();
        return;
      }
      TProcedure * reg = procRef.find( m );
      if ( !reg ) { m->outputFail( (Int) GGGFail::ProcedureNotFound ); return; }
      m->output( procedureHeaderLine( reg ) );
      m->output( (Char) End );
      for ( size_t i = 0; i < reg->lines.size() && m->work(); i++ ) {
        String line( FlowProcedureLine );
        line += (Char) EndArgument;
        line += (Char) GGG::Offset;
        line += std::to_string( (long) i );
        line += (Char) EndArgument;
        line += (Char) GGG::Value;
        line += (Char) GGG::StringToEOL;
        line += reg->lines[i];
        m->output( line );
        m->output( (Char) End );
      }
      m->outputOK();
    }
  };
  using ProcedureRead = ProcedureReadT<>;

}
#endif
