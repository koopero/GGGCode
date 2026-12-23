//
// How much a program may do (limits.maxWork) for one line of the host's, with
// everything that line sets running, or for one poll().
//
// A unit is about one value: read, written, sampled or stepped over. Text costs
// a unit per 8 characters. Every loop whose length a program controls spends as
// it goes and stops when spend() says no, so the same check also lets a reset,
// or the host's shouldStop(), break into a long command. Mirrors
// cxx/include/Work.h.
//

// Units between two calls of the host's shouldStop().
export const AskEvery = 1024

export class WorkMeter {
  private used = 0
  private untilAsk = AskEvery
  private characters = 0
  private interrupted = false
  private why:string|undefined

  constructor( private limit:() => number|undefined, private ask:() => boolean|undefined ) {}

  // True once the running work has to stop.
  get over() : boolean {
    return this.interrupted || !!this.why
  }

  // Why; undefined when it hasn't, or when a reset stopped it.
  get reason() : string|undefined {
    return this.interrupted ? undefined : this.why
  }

  // Pay for `units` of work about to be done. False when it must not be.
  spend( units = 1 ) : boolean {
    if ( this.interrupted || this.why ) return false
    this.used += units
    const limit = this.limit()
    if ( limit && this.used > limit ) {
      this.why = "too much work"
      return false
    }
    if ( ( this.untilAsk -= units ) <= 0 ) {
      this.untilAsk = AskEvery
      if ( this.ask() ) this.why = "stopped by the host"
    }
    return !this.over
  }

  spendText( length:number ) : boolean {
    this.characters += length
    const units = Math.floor( this.characters / 8 )
    this.characters %= 8
    return units ? this.spend( units ) : !this.over
  }

  // A reset is waiting: stop, and say nothing.
  interrupt() {
    this.interrupted = true
  }

  clearInterrupt() {
    this.interrupted = false
  }

  // The next line of the host's starts afresh.
  renew() {
    this.used = 0
    this.characters = 0
    this.why = undefined
  }
}
