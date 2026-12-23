#pragma once
#include "./Types.h"
#include "./List.h"
#include "./Memory.h"
#include <cctype>
#include <functional>
#include <memory>

namespace ggg {
  template <class T> class MachineT;

  // Decision returned by a control frame's beforeCommand() once a command is
  // formalized (its name is known). Mirrors the TS CommandDecision in
  // ts/ggg/Language.ts -- hand-written in both languages since it is behavioral,
  // not a wire constant.
  enum class CommandDecision { Run, Capture, Skip, Error };

  // Lightweight view of a just-formalized command handed to a control frame
  // before dispatch. The frame inspects the name to decide run/capture/skip.
  template <class T = DefaultTraits>
  struct CommandViewT {
    String command;             // e.g. "P10", "T0"
    Char code;                  // leading code letter
    typename T::Number number;  // numeric suffix
  };
  using CommandView = CommandViewT<>;

  // A control frame sits on the machine's frame stack. Before each subsequent
  // command is dispatched, the top frame decides whether to run it, capture its
  // raw source into a body, skip it, or fail. captureLine() receives the raw
  // source of a captured line at end-of-line.
  template <class T = DefaultTraits>
  class ControlFrameT {
  public:
    virtual ~ControlFrameT() {}
    virtual CommandDecision beforeCommand( MachineT<T>&, const CommandViewT<T>& ) = 0;
    // False when there is no memory for the line.
    virtual bool captureLine( MemoryBudget&, const String& ) { return true; }
    // Give up the block's body but go on reading to its end, so that the lines
    // of a refused body are never run as commands. False for a frame that has
    // no body.
    virtual bool drop() { return false; }
    // Lines dispatched while this frame is on top are passed over, not run, so
    // they cost nothing against the work budget (the T21 label seek).
    virtual bool free() const { return false; }
    // True for a T21 seek frame looking for this label: T20 asks, rather than
    // casting, so the build needs no RTTI.
    virtual bool seeksLabel( const String& ) const { return false; }
  };
  using ControlFrame = ControlFrameT<>;

  // A T-extension procedure body: source lines, addressable by name/index via
  // the standard List container.
  class TProcedure : public ListItem {
  public:
    std::vector<String> lines;
    MemoryCharge charge;             // the procedure and its name
    MemoryCharge bodyCharge;         // its lines
  };

  // A body's lines while it runs, shared by every pass of an iteration.
  struct BlockBody {
    std::vector<String> lines;
    String iterRegister;             // the name an iteration writes its value to
    MemoryCharge charge;
  };

  // One run of a body the machine queued: a procedure call, the half of a
  // conditional that ran, one pass of an iteration, one async fire. It owns its
  // lines so the run can be restarted (T21 jumps) even if T10 redefines the
  // procedure meanwhile. Host input belongs to no block: the stream keeps no
  // lines to go back to. Mirrors the TS Block.
  struct Block {
    std::shared_ptr<BlockBody> body;
    const std::vector<String> & lines() const { return body->lines; }
  };
  using BlockRef = std::shared_ptr<Block>;

  // An item in the machine's pending queue: either line `index` of `block`, to
  // re-feed through the parser, or a callback (setting the iteration register
  // between loop-body copies; the end-of-seek check after a T21 restart). A
  // callback tagged with a block is dropped when that block restarts. Mirrors
  // the TS QueueItem { line | callback }.
  struct PendingItem {
    bool isCallback = false;
    BlockRef block;
    size_t index = 0;
    std::function<void()> callback;
    const String & line() const { return block->lines()[index]; }
  };

  // What a queued item takes: itself, and its pass's block or its callback.
  constexpr size_t MemoryPerQueued = sizeof( PendingItem ) + 128;

  // A procedure exported as asynchronous (T12), fired by the host through
  // Machine::poll(). The body POINTER is held rather than the name so a T10
  // redefine is picked up by an already-scheduled export. nextDue is unset until
  // the first poll: at export time the machine has no clock. remaining < 0 means
  // unbounded -- the host, not the language, decides when to stop granting ticks.
  struct AsyncProcedure {
    unsigned long id = 0;          // its own, even when it replaces one of the same name
    String name;
    TProcedure * body = nullptr;
    unsigned long interval = 0;
    long remaining = -1;
    bool started = false;
    unsigned long nextDue = 0;
  };

  // Trim leading/trailing whitespace; matches the TS source = str.trim() used
  // when recording captured command lines.
  inline String trimSource( const String& s ) {
    size_t a = 0, b = s.size();
    while ( a < b && std::isspace( (unsigned char) s[a] ) ) a++;
    while ( b > a && std::isspace( (unsigned char) s[b-1] ) ) b--;
    return s.substr( a, b - a );
  }
}
