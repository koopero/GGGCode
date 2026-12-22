#pragma once
#include "./Types.h"
#include "./ggg/Limits.h"
#include <cstddef>
#include <cstdint>

//
// How much a program may do (limits.maxWork) for one line of the host's, with
// everything that line sets running, or for one poll().
//
// A unit is about one value: read, written, sampled or stepped over. Text costs
// a unit per 8 characters. Every loop whose length a program controls spends as
// it goes and stops when spend() says no, so the same check also lets a reset,
// or the host's shouldStop(), break into a long command. Mirrors ts/ggg/Work.ts.
//
namespace ggg {
  class WorkMeter {
  public:
    using Ask = bool (*)( void * );

  private:
    const MachineLimits &limits;
    Ask ask;
    void *host;
    std::int64_t used = 0;
    std::int64_t untilAsk = AskEvery;
    size_t characters = 0;
    volatile bool interrupted = false;
    const char *why = nullptr;

  public:
    // Units between two calls of the host's shouldStop().
    static constexpr std::int64_t AskEvery = 1024;

    WorkMeter( const MachineLimits &_limits, Ask _ask, void *_host )
      : limits( _limits ), ask( _ask ), host( _host ) {}
    WorkMeter( const WorkMeter & ) = delete;
    WorkMeter & operator=( const WorkMeter & ) = delete;

    // True once the running work has to stop.
    bool over() const { return why || interrupted; }
    // Why, or nullptr when it hasn't, or when a reset stopped it.
    const char *reason() const { return interrupted ? nullptr : why; }

    // Pay for `units` of work about to be done. False when it must not be.
    bool spend( std::int64_t units = 1 ) {
      if ( over() ) return false;
      used += units;
      if ( limits.maxWork > 0 && used > limits.maxWork ) {
        why = "too much work";
        return false;
      }
      if ( ( untilAsk -= units ) <= 0 ) {
        untilAsk = AskEvery;
        if ( ask( host ) ) why = "stopped by the host";
      }
      return !over();
    }

    bool spendText( size_t length ) {
      characters += length;
      const size_t units = characters / 8;
      characters %= 8;
      return units ? spend( (std::int64_t) units ) : !over();
    }

    // A reset is waiting: stop, and say nothing.
    void interrupt() { interrupted = true; }
    // The next line of the host's starts afresh.
    void renew() { used = 0; characters = 0; why = nullptr; }
    void clearInterrupt() { interrupted = false; }
  };

  // For loops that also run outside a machine, where there is no meter.
  inline bool spendWork( WorkMeter *meter, std::int64_t units = 1 ) {
    return !meter || meter->spend( units );
  }
}
