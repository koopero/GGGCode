import { GGG, GGGFail, Hooks, Token, TokenArg, Command, Commands, HookArgs, CasedString, Primitive, CommandDecision } from "./Language"
import ParseLines, { ParseLinesArgs } from "./ParseLines"
import { EventEmitter } from "../common/events"
import { isArray, isNumber, isString, isBoolean, isDefined, utf8Length } from "../common/util"
import NamedList, { NamedListItem } from "./NamedList"
import { SolveOptions, Solve, SolveOverflow } from "./Solve"
import type { EnumDomain } from "./EnumRepository"
import { WorkMeter } from "./Work"
import { MemoryBudget, MemoryLimits, MemoryPerLine, MemoryPerObject, MemoryPerQueued, MemoryPool, linesMemory } from "./Memory"

// One run of a body the machine queued: a procedure call, the half of a
// conditional that ran, one pass of an iteration, one async fire. Its lines are
// kept so the run can be restarted (T21 jumps). Host input belongs to no block:
// the stream keeps no lines to go back to.
export type Block = {
  lines:string[]
  // The memory the lines take while any queued line still refers to them,
  // shared by every pass of an iteration.
  body?:{ uses:number }
}

type QueueItem = {
  callback?: () => void
  // A callback the host waits on (run and poll resolve through one): it runs
  // even when the work before it is dropped.
  always?: boolean
  line?: Token
  ref?: object
  // Enqueued by the MACHINE (a procedure body), not fed by the host. Only this
  // counts against the work budget, so the budget measures re-entrant work in
  // both engines: C++ feeds host input straight to parse(), so its counter
  // never sees it either.
  work?: boolean
  // Only tells the host something: no part of the program's queue.
  event?: boolean
  // The block this line is part of (machine-enqueued lines only). A callback
  // tagged with a block is dropped when that block restarts.
  block?: Block
}

type StackItem = {
  command:Command,
  state:{ [key:string]:any },
  pointer?: QueueItem,
  capture?: string[],
  depth?: number,
  // A body refused for want of memory: read to its end, then forgotten.
  dropped?: boolean,
  // Lines dispatched while this frame is on top are passed over, not run, so
  // they cost nothing against the work budget (the T21 label seek).
  free?: boolean,
}

type gggRegister = NamedListItem

type MachineRegisterList = NamedList<gggRegister>



export type MachineProps = {
  commands?: Commands
  state?:{ [key:string]:any }
  limits?:MachineLimits
  shouldStop?:() => boolean
}


export enum MachineEvents {
  Output = "output",
  Fail = "fail",
  // Every line the machine runs, before its hooks: a host replaying a run
  // follows these, each with the request id its line carried.
  Line = "line",
  // A block combinator (T9) deciding whether its condition holds: its block
  // runs, or its otherwise (T1) does.
  Block = "block",
  // Each time round an iterating block, before that pass's lines.
  Pass = "pass",
  // The machine was reset: anything kept about its program is gone.
  Reset = "reset",
}

export type LineEvent = { command:string, source?:string, requestId:number }
export type BlockEvent = { requestId:number, ran:boolean, passes?:number }
export type PassEvent = { requestId:number, pass:number, value:number }

export enum gggMessage {
  CommandNotFound = "Command not found",
}

// What a machine runs is bounded however it was written: a host may feed it any
// text. Each limit is live when set; the defaults (constructor) are finite.
export type MachineLimits = MemoryLimits & {
  // Buffers (Matrix registers) at once, and values in one buffer.
  maxRegisters?:number
  maxRegisterSize?:number
  // Axes in one buffer's shape.
  maxAxes?:number
  // Machine-enqueued work per host drive (see tick).
  maxQueue?:number
  maxAsync?:number
  // Values solved for one line, across its arguments: ranges, sweeps and
  // references all count.
  maxValues?:number
  // Work for one line of the host's and all it sets running (see Work.ts).
  maxWork?:number
  // Lines in one program handed to run(), and characters in one line.
  maxLines?:number
  maxLineLength?:number
  // Values one stream (gggsx) can hold; also its default capacity.
  maxStream?:number
}

// One scheduled async procedure (see poll). nextDue is undefined until the first
// poll: at export time the machine has no clock, so the schedule cannot start
// until the host supplies a `now`. remaining is undefined for an unbounded
// export -- the whole point of the feature, since the host, not the language,
// decides when to stop granting ticks.
export type AsyncProcedure = {
  name:string
  // The body register itself, not its name: the core has no knowledge of the
  // gggtx procedure vocabulary, and holding the object means a T10 redefine is
  // picked up by an already-scheduled export.
  body:{ lines?:string[] }
  interval:number
  remaining?:number
  nextDue?:number
}

function isBlankCommand( command:string ) {
  const compare = CasedString( command.trim() )
  return !compare || compare.startsWith( GGG.Okay )
}

import Matrix, { TextFails } from "./Matrix"
import { DimSize } from "./Dim"
import { StorageBytes } from "../ggggx/Storage"
import { FormatOkayNumber } from "./Format"


// What a buffer takes from the matrix pool.
const matrixMemory = ( size:number, bytesPerValue:number, name:string ) =>
  Math.max( size, 1 ) * bytesPerValue + MemoryPerObject + name.length

type MachineSolve = ( arg:Primitive|Primitive[], options? ) => Generator<number|string>

export default class Machine extends EventEmitter  {
  state:{ [key:string]:any } = {}

  limits:MachineLimits = {}
  // What the program holds of limits.maxMemory and the pools' own limits.
  memory:MemoryBudget
  // What the program has done of limits.maxWork.
  meter:WorkMeter = new WorkMeter( () => this.limits.maxWork, () => this.shouldStop() )
  private workReported = false
  
  commands:Commands = {}
  // All protocol message schemas known to this machine: executable commands
  // plus non-executable result records such as D-40 and D-51.
  messages:Record<string,Command> = {}
  // Machine-scoped because extensions and live reference domains vary by the
  // commands/registers loaded into this particular runtime.
  enumDomains:NamedList<EnumDomain> = new NamedList<EnumDomain>()
  commandState:{ [key:string]:any } = {}
  stack:StackItem[] = []
  queue:QueueItem[] = []
  queuePointer:number = 0
  // Work executed since the host last fed the machine. Depth-first re-insertion
  // keeps the queue SHALLOW during recursion, so a depth check alone never
  // catches a procedure that runs itself -- the total-work budget does. Reset
  // per drive (run/poll); mirrors the `processed` counter in C++ drainPending.
  queueWork:number = 0
  // The block of the line now running; undefined for host input.
  currentBlock:Block|undefined = undefined
  runningCommand:Command|null = null
  // Request id (the O<id> arg) echoed on this line's return so it can be
  // correlated; defaults to 1, which renders the terminator as OK.
  requestId:number = 1
  registers:Map<object,NamedList<gggRegister>> = new Map<object,NamedList<gggRegister>>()

  // Procedures exported as asynchronous (T12), fired by the host through poll().
  // Insertion-ordered: due procedures run in the order they were exported.
  schedule:AsyncProcedure[] = []

  // True while drainQueue runs; tick() is then a no-op.
  private draining = false

  private resetRequested = false
  // Buffers programs made, and how the host's own were before a program
  // changed their name or shape. reset() drops the first and restores the rest.
  private made = new Set<Matrix>()
  private hostState = new Map<Matrix,{ name:string, dim:number[], storage:string }>()

  constructor( props:MachineProps = {} ) {
    super()
    if ( props.commands ) {
      this.addCommands( props.commands )
    }

    this.state = props.state ? props.state : {}
    // Defaults matter: the guards are written `if ( limits.maxQueue && ... )`,
    // so an absent limit silently DISABLES them. These mirror the generated C++
    // defaults in cxx/include/ggg/Limits.h (source: ts/cxx/CxxLimits.ts).
    this.limits = {
      maxQueue: 1024,
      maxAsync: 16,
      maxRegisters: 256,
      // Room for an image (2048 by 2048, one channel), and for a line to read
      // a whole buffer. A host that runs small programs sets its own.
      maxRegisterSize: 0x400000,
      maxAxes: 8,
      maxValues: 0x400000,
      // About ten seconds of the slowest work, a large G41 kernel.
      maxWork: 0x800000,
      maxLines: 0x10000,
      maxLineLength: 0x10000,
      maxStream: 256,
      // Bytes a program may hold, in all and per pool (see Memory.ts). The
      // pools together stay under the total, so filling one leaves the others.
      maxMemory: 0x10000000,
      maxMatrixMemory: 0xC000000,
      maxProcedureMemory: 0x1000000,
      maxStreamMemory: 0x1000000,
      ...( props.limits || {} ),
    }
    this.memory = new MemoryBudget( () => this.limits )
    if ( props.shouldStop ) this.shouldStop = props.shouldStop
  }


  // Put the machine back as the host set it up, whatever a program has done: no
  // open block, queued or scheduled work, procedures or program-made buffers.
  // The host's own buffers stay, under the names and shapes they had, with
  // whatever values the program left in them; commands and limits stay too.
  // Everything a program made is let go, so a host must look its buffers up
  // again. A run() or poll() still waiting resolves with what it had printed.
  //
  // Safe at any time, from an output listener, a hook or shouldStop() too: it
  // breaks into a running line at the next unit of work. Lines run after this call
  // run on the fresh machine. Mirrors MachineT::reset() in C++.
  reset() {
    this.resetRequested = true
    this.meter.interrupt()
    this.dropQueued( item => !item.always )
    if ( !this.draining ) this.finishReset()
  }

  // Asked about every AskEvery units of work. Return true to stop the running
  // line, and what it queued, with LimitExceeded: when a deadline has passed,
  // say. It may call reset() instead. A host sets it here or as a constructor
  // prop: no timer fires while a program runs.
  shouldStop() : boolean {
    return false
  }

  // Pay for work about to be done, in a hook that loops. False when the hook
  // should return at once: the machine reports why.
  work( units = 1 ) : boolean {
    return this.meter.spend( units )
  }

  // Report that the work ran out, once, and stop the run.
  private stopWork() {
    const { reason } = this.meter
    if ( !reason || this.workReported ) return
    this.workReported = true
    this.abortRun( GGGFail.LimitExceeded, reason )
  }

  // A line of the host's, or a poll, starts with its whole allowance.
  private renewWork() {
    this.meter.renew()
    this.workReported = false
  }

  private finishReset() {
    this.resetRequested = false
    this.meter.clearInterrupt()
    this.renewWork()
    // What the stopped line queued after the call.
    this.dropQueued( item => !!item.work || !!( item.callback && !item.always ) )
    this.clearFrames()
    this.schedule = []
    this.commandState = {}
    this.queueWork = 0
    this.currentBlock = undefined
    this.runningCommand = null
    this.requestId = 1

    // A register class marked so holds only what programs define (procedures).
    for ( const registerClass of [ ...this.registers.keys() ] ) {
      if ( ( registerClass as any ).programMade ) this.registers.delete( registerClass )
    }
    const buffers = this.getRegisterList( Matrix ) as NamedList<Matrix>
    buffers.removeIf( buffer => this.made.has( buffer ) )
    for ( const [ buffer, { name, dim, storage } ] of this.hostState ) {
      if ( buffers.list[ buffer.index ] !== buffer ) continue
      buffers.setItemName( buffer, name )
      buffer.restoreShape( dim, storage )
    }
    this.made.clear()
    this.hostState.clear()
    this.memory.clear()
    if ( this.midLine ) this.output( "\n" )
    this.emit( MachineEvents.Reset )
  }

  write( code:string ) {
    this.run( code )
  }

  addCommands( data: { [key:string]: Command } ) {
    for ( const key in data ) {
      const command = data[key]
      this.commands[key] = command
      this.addMessage( key, command )
    }
  }

  addMessage( key:string, message:Command ) {
    this.messages[key] = message
    for ( const domain of message.domains || [] ) this.addEnumDomain( domain )
    for ( const arg of Object.values( message.args || {} ) ) {
      if ( arg.domain ) this.addEnumDomain( arg.domain )
    }
    for ( const recordKey in message.records || {} ) {
      this.addMessage( recordKey, message.records![recordKey] as Command )
    }
  }

  addEnumDomain( domain:EnumDomain ) {
    const byIndex = this.enumDomains.get( domain.index )
    const byName = this.enumDomains.get( domain.name )
    if ( byIndex && byIndex !== domain ) {
      throw new Error( `Enum group index ${domain.index} is already owned by ${byIndex.name}` )
    }
    if ( byName && byName !== domain ) {
      throw new Error( `Enum group name ${domain.name} is already owned by index ${byName.index}` )
    }
    if ( !byIndex && !byName ) this.enumDomains.add( domain )
  }

  // Whether the last output left its line unfinished.
  private midLine = false

  output( tokens: string | string[] | Token | Token[] ) {
    for ( const token of ( isArray( tokens ) ? tokens : [ tokens ] ) as ( string | Token )[] ) {
      if ( typeof token !== "string" ) this.midLine = !token?.eol
      else if ( token ) this.midLine = !token.endsWith( "\n" )
      this.meter.spendText( typeof token === "string" ? token.length : 16 )
      this.emit( MachineEvents.Output, token )
    }
  }

  // Success return: the O<id> terminator. The id renders via FormatOkayNumber,
  // so the default id 1 still reads OK.
  outputOk( comment?:string ) {
    // A command that was stopped part way has not succeeded.
    if ( this.meter.over ) return
    this.output( { code: `${GGG.Okay}${FormatOkayNumber( this.requestId )}`, comment, eol: true } )
  }

  // Failure return: the same O<id> terminator plus an F<code> arg (and optional
  // comment). The presence of the F arg -- not the id -- is what signals failure.
  outputFail( code:number, comment?:string ) {
    // A command stopped part way leaves its line open. The status needs a line
    // of its own, or it reads as part of the data.
    if ( this.midLine ) this.output( "\n" )
    this.output( {
      code: `${GGG.Okay}${FormatOkayNumber( this.requestId )}`,
      args: [ { code: `${GGG.Failure}${code}` } ],
      comment,
      eol: true,
    } )
  }

  // Run the queue from queuePointer to its end. Lines run straight through, one
  // after another, waiting on microtasks only (and on a hook that is truly
  // async), never on a timer: a browser clamps nested setTimeout(0) to about
  // 4ms a line. Re-entrant calls while it runs are a no-op; whatever they
  // queued, the running loop reaches.
  tick() {
    if ( this.draining ) return
    this.drainQueue()
  }

  private async drainQueue() {
    this.draining = true
    try {
      const { queue, limits } = this
      for (;;) {
        if ( this.resetRequested ) this.finishReset()
        // Let go of what has run, so a long session doesn't keep every line.
        if ( this.queuePointer > 1024 || this.queuePointer >= queue.length ) {
          queue.splice( 0, this.queuePointer )
          this.queuePointer = 0
        }
        const item = queue[this.queuePointer]
        if ( !item ) return

        const { callback, line } = item
        if ( callback ) {
          try {
            callback()
          } catch ( error ) {
            this.commandFailed( error )
          }
          this.queuePointer++
          continue
        }

        const top = this.stack[this.stack.length-1]
        const free = !!( top && top.free )
        if ( line && item.work && !free && limits.maxQueue && ++this.queueWork > limits.maxQueue ) {
          // Budget spent: drop the queued WORK and report, rather than letting a
          // self-running procedure spin forever. Callbacks are kept -- run()/poll()
          // resolve through a sentinel callback, so removing those would swap a
          // spin for a promise that never settles.
          // The host's own lines stay too, as in C++, which never queues them.
          this.dropQueued( item => !!( item.line && item.work ), this.queuePointer )
          // A block the dropped work left open would swallow the next lines.
          this.clearFrames()
          this.queueWork = 0
          this.outputFail( GGGFail.QueueOverflow )
          // queuePointer now addresses the next surviving item.
          continue
        }

        if ( line ) {
          if ( !item.work ) this.renewWork()
          this.currentBlock = item.block
          try {
            await this.execLine( line )
          } catch ( error ) {
            // A hook that throws fails its own line, not the machine: without
            // this the rejection escapes drainQueue, run() never settles and
            // the host process dies on an unhandled rejection.
            this.commandFailed( error )
          } finally {
            this.currentBlock = undefined
          }
          this.released( item )
        }
        this.queuePointer++
      }
    } finally {
      this.draining = false
    }
  }


  // Report a command that threw: a CommandFailed terminator carrying the
  // error's message (one line of it) as its comment, and a Fail event with the
  // error itself for the host to log. The run goes on with the next line.
  private commandFailed( error:unknown ) {
    const message = error instanceof Error ? error.message : String( error )
    this.emit( MachineEvents.Fail, error )
    this.outputFail( GGGFail.CommandFailed, message.split( /\r?\n/ )[0] || undefined )
  }


  // --- Control frames ---------------------------------------------------
  // A frame's command exposes a Hooks.Stack hook that, before each subsequent
  // command is dispatched, returns a CommandDecision (run/capture/skip/error).
  // Flow-control commands (gggtx T-series) push/pop frames to capture and
  // re-run source. See execLine for the gate.

  pushFrame( frame:StackItem ) {
    this.stack.push( frame )
  }

  popFrame() : StackItem | undefined {
    const frame = this.stack.pop()
    if ( frame ) {
      this.memory.release( frame )
      this.memory.release( frame.state )
    }
    return frame
  }

  // Give up a block's body but go on reading to its end, so that the lines of a
  // refused body are never run as commands.
  dropFrame( frame:StackItem ) {
    frame.dropped = true
    frame.capture = []
    this.memory.release( frame )
  }

  private clearFrames() {
    while ( this.stack.length ) this.popFrame()
  }

  // Splice parsed source lines into the queue so they run immediately after the
  // current item. Bounded by limits.maxQueue to keep recursion/queue growth in
  // check; on overflow the lines are dropped and a failure return is emitted.
  // The lines run as one block (see Block) unless the caller names the block.
  enqueueLines( lines:string[], block:Block = { lines } ) : boolean {
    const { queue, queuePointer, limits } = this
    // Outstanding depth, not queue.length: consumed items are never removed from
    // the array (queuePointer just advances), so length is a lifetime total and
    // would cap a long session. Mirrors the C++ pending.size() check.
    if ( limits.maxQueue && ( queue.length - queuePointer ) + lines.length > limits.maxQueue ) {
      this.outputFail( GGGFail.QueueOverflow )
      return false
    }
    if ( !this.payForLines( lines, 1 ) ) return false
    const parsed = ParseLines( lines.join( GGG.End ) )
    if ( !this.holdBody( block, parsed.length ) ) return false
    const items:QueueItem[] = parsed.map( line => ( { line, work: true, block } ) )
    queue.splice( queuePointer + 1, 0, ...items )
    return true
  }

  // Pay for running these lines `times` over. Even a line a jump passes over has
  // to be read.
  private payForLines( lines:string[], times:number ) : boolean {
    const length = lines.reduce( ( sum, line ) => sum + line.length + 8, 0 )
    if ( this.meter.spendText( length * times ) ) return true
    this.stopWork()
    return false
  }

  // Reserve memory for `count` queued lines of a block, and for its body the
  // first time. Stops the run and returns false when there is none.
  private holdBody( block:Block, count:number ) : boolean {
    const { memory } = this
    if ( !count ) return true
    const fresh = !block.body?.uses
    const body = block.body = block.body || { uses: 0 }
    if ( ( fresh && !memory.charge( body, MemoryPool.Procedure, linesMemory( block.lines ) ) )
      || !memory.add( this.queue, MemoryPool.Work, count * MemoryPerQueued ) ) {
      if ( fresh ) memory.release( body )
      this.abortRun( GGGFail.LimitExceeded, "out of memory" )
      return false
    }
    body.uses += count
    return true
  }

  // A queued line is done with, or dropped.
  private released( { line, block }:QueueItem ) {
    if ( !line || !block?.body ) return
    this.memory.add( this.queue, MemoryPool.Work, -MemoryPerQueued )
    if ( !--block.body.uses ) this.memory.release( block.body )
  }

  // Take the items `gone` picks out of the queue, from `start` (by default the
  // one after the current item).
  private dropQueued( gone:( item:QueueItem ) => boolean, start = this.queuePointer + ( this.draining ? 1 : 0 ) ) {
    const { queue } = this
    const kept:QueueItem[] = []
    for ( let i = start; i < queue.length; i++ ) {
      if ( gone( queue[i] ) ) this.released( queue[i] )
      else kept.push( queue[i] )
    }
    queue.length = Math.min( start, queue.length )
    for ( const item of kept ) queue.push( item )
  }

  // Restart the block of the running line: drop what is left of it (its lines,
  // and a check left by an earlier restart) and queue
  // all of its lines again, to run next. `after` runs once they have. The
  // block's remaining lines sit right after the current item (the queue runs
  // depth-first), but they are found by identity, not position. Returns false
  // when the running line belongs to no block (host input) or the queue is full.
  restartBlock( after?: () => void ) : boolean {
    const block = this.currentBlock
    if ( !block ) return false
    const { queue } = this
    this.dropQueued( item => item.block === block, this.queuePointer + 1 )
    if ( !this.enqueueLines( block.lines, block ) ) return false
    if ( after ) {
      let end = this.queuePointer + 1
      while ( queue[end] && queue[end].block === block ) end++
      // Tagged with the block, so a later restart drops it with the lines.
      queue.splice( end, 0, { callback: after, block } )
    }
    return true
  }

  // Stop the run: drop what is queued after the current line, close any open
  // block, and report why. Going past a limit drops the host's later lines too;
  // any other failure only what the program queued, as in C++.
  abortRun( code:number, comment?:string ) {
    const limit = code === GGGFail.LimitExceeded
    this.dropQueued( ( { line, work, callback, always } ) =>
      !!work || !!( callback && !always ) || ( limit && !!line ), this.queuePointer + 1 )
    this.clearFrames()
    this.outputFail( code, comment )
  }

  // Whether one more buffer, or a buffer of this many values, fits the limits.
  // Reports and returns false when it doesn't.
  checkRegister( size:number, adding:boolean ) : boolean {
    const { maxRegisterSize, maxRegisters } = this.limits
    if ( maxRegisterSize && size > maxRegisterSize ) {
      this.abortRun( GGGFail.LimitExceeded, "buffer too large" )
      return false
    }
    if ( adding && maxRegisters && this.getRegisterList( Matrix ).list.length >= maxRegisters ) {
      this.abortRun( GGGFail.LimitExceeded, "too many buffers" )
      return false
    }
    return true
  }

  // Whether the program may give a buffer this shape: `buffer` in place, or a
  // new one when undefined. Reports and stops the run when it may not. Old and
  // new cells are both in memory while they move across, so the whole new size
  // has to fit beside the old one. `text` is the bytes of text it will hold.
  checkMatrix( buffer:Matrix|undefined, dim:number[], bytesPerValue:number, name:string, text = 0 ) : boolean {
    const { maxAxes } = this.limits
    if ( maxAxes && dim.length > maxAxes ) {
      this.abortRun( GGGFail.LimitExceeded, "too many axes" )
      return false
    }
    const size = DimSize( dim )
    if ( !this.checkRegister( size, !buffer ) ) return false
    if ( !this.memory.fits( MemoryPool.Matrix, matrixMemory( size, bytesPerValue, name ) + text ) ) {
      this.abortRun( GGGFail.LimitExceeded, TextFails.OutOfMemory )
      return false
    }
    return true
  }

  // Put one value a program gives in a cell of a text buffer. Answers why it
  // can't be, leaving the cell as it was. A cell outside the buffer is passed
  // over, as a number is.
  writeText( buffer:Matrix, index:number, value:string|number ) : TextFails|undefined {
    if ( !( index >= 0 && index < buffer.size ) ) return
    if ( !isString( value ) ) return TextFails.NotText
    const bytes = utf8Length( value )
    if ( buffer.storage.longest && bytes > buffer.storage.longest ) return TextFails.TooLong
    if ( !this.meter.spendText( bytes ) ) return
    const more = bytes - utf8Length( buffer.readText( index ) || "" )
    if ( more > 0 && !this.memory.add( buffer, MemoryPool.Matrix, more ) ) return TextFails.OutOfMemory
    buffer.writeText( value, index )
    if ( more < 0 ) this.memory.add( buffer, MemoryPool.Matrix, more )
  }

  // Report what writeText() answered. Too little memory stops the run, as it
  // does for any buffer.
  failText( why:TextFails ) {
    if ( why === TextFails.OutOfMemory ) this.abortRun( GGGFail.LimitExceeded, why )
    else this.outputFail( GGGFail.LimitExceeded, why )
  }

  // Tell the machine a program made this buffer. Its memory counts from now on,
  // and reset() removes it.
  madeMatrix( buffer:Matrix ) {
    this.made.add( buffer )
    this.chargeMatrix( buffer )
  }

  // Tell the machine a program is about to change a buffer's name or shape, so
  // that reset() can put a host's own buffer back.
  keepHostState( buffer:Matrix ) {
    if ( this.made.has( buffer ) || this.hostState.has( buffer ) ) return
    this.hostState.set( buffer, { name: buffer.name, dim: [ ...buffer.dim ], storage: buffer.storage.name } )
  }

  // Bring a buffer's memory up to date with its shape and name.
  chargeMatrix( buffer:Matrix ) {
    this.memory.charge( buffer, MemoryPool.Matrix,
      matrixMemory( buffer.size, StorageBytes( buffer.storage ), buffer.name ) + buffer.textBytes )
  }

  private iterRegister( id:string|number ) : Matrix|undefined {
    const { named, list } = this.getRegisterList( Matrix )
    return ( ( typeof id === "string" ) ? named[id] : list[id] ) as Matrix | undefined
  }

  // Write a scalar at a flat offset in the iteration register, addressable by
  // name or index. An on-demand register is sized through that offset.
  setIterRegister( id:string|number, value:number, offset:number = 0 ) {
    const list = this.getRegisterList( Matrix )
    let reg = this.iterRegister( id )
    offset = Math.trunc( offset )
    if ( !reg ) {
      const size = Math.max( 1, offset + 1 )
      if ( !this.checkMatrix( undefined, [ size ], 8, String( id ) ) ) return
      if ( !this.work( size ) ) return this.stopWork()
      // Registers are dense, as for G30: a new one by index takes the next.
      if ( typeof id === "number" && id !== list.list.length ) {
        this.abortRun( GGGFail.BufferNotFound, "Buffer not found." )
        return
      }
      reg = new Matrix( { dim: [size], data: new Array( size ).fill( 0 ) } )
      list.add( reg, ( typeof id === "string" ) ? { name: id } : { index: id } )
      this.madeMatrix( reg )
    }
    reg.write( [value], offset )
  }

  // Run a captured body once per value, writing each value into the iteration
  // register immediately before its body copy so the body reads the current
  // value via a reference. Writes are interleaved as callback queue items so
  // each pass sees its own value. Bounded by limits.maxQueue.
  enqueueLoop(
    values:number[],
    body:string[],
    id:string|number|undefined,
    offset:number = 0,
    onPass?:( pass:number, value:number ) => void
  ) {
    const { queue, queuePointer, limits } = this
    // A pass's value is a number, which a buffer of text can't take.
    if ( id !== undefined && this.iterRegister( id )?.isText ) {
      this.failText( TextFails.NotText )
      return
    }
    // Counted before anything is built: a long list of values times a long body
    // is far more than the queue would take. The host's own lines and events
    // don't count, so the limit is the same whatever follows the loop.
    const each = body.length + ( id !== undefined ? 1 : 0 )
    let queued = 0
    for ( let i = queuePointer + 1; i < queue.length; i++ ) {
      const { line, work, always, event } = queue[i]
      if ( always || ( line && !work ) ) break
      if ( !event ) queued++
    }
    if ( limits.maxQueue && queued + values.length * each > limits.maxQueue ) {
      this.outputFail( GGGFail.LoopOverflow )
      return
    }
    if ( !this.payForLines( body, values.length ) ) return
    const bodyLines = ParseLines( body.join( GGG.End ) )
    // Every pass runs the same lines, so they are held once.
    const shared:Block = { lines: body }
    if ( !this.holdBody( shared, values.length * bodyLines.length ) ) return
    const items:QueueItem[] = []
    values.forEach( ( value, pass ) => {
      // Each pass is its own block, so a jump restarts only the pass it is in
      // and the pass keeps its value.
      const block:Block = { lines: body, body: shared.body }
      if ( onPass ) items.push( { callback: () => onPass( pass, value ), event: true } )
      if ( id !== undefined ) {
        const regId = id
        const regOffset = offset
        items.push( { callback: () => this.setIterRegister( regId, value, regOffset ) } )
      }
      for ( const line of bodyLines ) {
        items.push( { line, work: true, block } )
      }
    } )
    queue.splice( queuePointer + 1, 0, ...items )
  }

  // --- Async procedures -------------------------------------------------
  // The language has bounded T9 V iteration but no unbounded loop construct.
  // Open-ended repetition comes from exporting a procedure (T12) and letting
  // the HOST call poll() -- so a runaway program
  // consumes host ticks the host can stop granting, instead of spinning inside
  // the parser. This is what makes the language Turing complete without making
  // it possible to hang the machine.

  // Schedule (or reschedule) a procedure. A count of 0 cancels; undefined runs
  // it indefinitely. Re-exporting an existing name replaces its schedule,
  // mirroring T10's silent redefine.
  scheduleProcedure( name:string, body:{ lines?:string[] }, interval:number, count?:number ) : boolean {
    this.cancelProcedure( name )
    if ( count !== undefined && !( count > 0 ) ) return true   // G0 is a cancel, not a schedule
    const { limits } = this
    if ( limits.maxAsync && this.schedule.length >= limits.maxAsync ) {
      this.outputFail( GGGFail.QueueOverflow )
      return false
    }
    const entry:AsyncProcedure = { name, body, interval, remaining: count }
    if ( !this.memory.charge( entry, MemoryPool.Work, MemoryPerObject + name.length ) ) {
      this.outputFail( GGGFail.LimitExceeded, "out of memory" )
      return false
    }
    this.schedule.push( entry )
    return true
  }

  cancelProcedure( name:string ) {
    for ( const entry of this.schedule ) if ( entry.name === name ) this.memory.release( entry )
    this.schedule = this.schedule.filter( entry => entry.name !== name )
  }

  // Fire every procedure whose interval has elapsed, each body drained before the
  // next fires, so a body that cancels or reschedules another is heeded. Each due procedure fires AT MOST ONCE per poll: after a
  // long gap the next deadline is rebased on `now` rather than catching up, so a
  // late host cannot trigger a burst of queued bodies.
  async poll( now:number ) : Promise<number> {
    this.queueWork = 0            // fresh budget per host drive
    if ( !this.draining ) this.renewWork()
    let fired = 0

    for ( const entry of this.schedule.slice() ) {
      if ( this.meter.over ) break
      if ( !this.schedule.includes( entry ) ) continue   // cancelled or replaced since
      if ( entry.nextDue === undefined ) {
        // First sight of this entry: the schedule starts from the host's clock.
        entry.nextDue = now + entry.interval
        if ( entry.interval > 0 ) continue
      }
      if ( now < entry.nextDue ) continue

      const lines = entry.body.lines
      if ( !lines ) {
        this.cancelProcedure( entry.name )
        continue
      }

      entry.nextDue = now + entry.interval
      if ( entry.remaining !== undefined ) {
        entry.remaining--
        if ( entry.remaining <= 0 ) this.cancelProcedure( entry.name )
      }

      this.enqueueLines( lines )
      fired++
      await this.drain()
    }
    return fired
  }

  // Resolve once everything currently queued has run. Same sentinel-callback
  // trick as run(): push a marker and wait for the queue to reach it.
  drain() : Promise<void> {
    return new Promise<void>( resolve => {
      this.queue.push( { callback: () => resolve(), always: true } )
      this.tick()
    } )
  }

  getRegisterList( registerClass:object ) : NamedList<gggRegister> {
    let registers = this.registers.get( registerClass )
    if ( !registers ) {
      registers = new NamedList<gggRegister>()
      this.registers.set( registerClass, registers )
    }
    return registers
  }
  

  getRegister( registerClass:object, id:string|number, defaultRegister?:gggRegister ) : gggRegister|undefined {
    let registers = this.registers.get( registerClass )

    if ( defaultRegister ) {
      if ( !registers ) {
        registers = new NamedList<gggRegister>()
        this.registers.set( registerClass, registers )
      }

      const register = registers.get( id )
      if ( !register ) {
        registers.add( defaultRegister, id )
        return defaultRegister
      }
    }

    if ( !registers ) return
    return registers.get( id )
  }

  getMatrix( id:string|number|null|undefined ) : Matrix|undefined {
    // Nothing named is nothing found. (NamedList.get would give its first item.)
    if ( id === undefined || id === null || id === "" ) return
    const register = this.getRegister( Matrix, id )
    if ( register ) {
      return register as Matrix
    }
  }

  *solve( arg:Primitive|Primitive[], options?:SolveOptions ) : Generator<number|string> {
    const MatrixResolveDefault = ( name:string ) => this.getMatrix( name )
    const { MatrixResolve = MatrixResolveDefault } = options || {}
    yield* Solve( arg, { MatrixResolve, ...options } )
  }

  async execLine( line:Token ) {
    try {
      await this.execCommand( line )
    } catch ( error ) {
      if ( !( error instanceof SolveOverflow ) ) throw error
      if ( this.resetRequested ) return
      // The line stops unfinished (its End never runs), so the run stops too.
      if ( this.meter.over ) this.stopWork()
      else this.abortRun( GGGFail.LimitExceeded, error.message )
    } finally {
      this.memory.release( line )
    }
  }

  private async execCommand( line:Token ) {
    const machine = this
    if ( line.command ) {
      const command = line.command
      if ( isBlankCommand( command ) )
        return

      // Universal request id: an O<id> arg tags this command so its return can
      // be correlated; defaults to 1 so the terminator reads OK. Reset per line
      // here -- the O arg itself is read in the dispatch block below, where we
      // can tell whether the command instead claims O as its own data arg.
      this.requestId = 1

      // Command gate: ask the top control frame what to do with this
      // now-formalized command before dispatching it.
      const { stack } = machine
      const top = stack[stack.length-1]
      let decision = CommandDecision.Run
      if ( top ) {
        const hook = top.command[Hooks.Stack]
        if ( hook ) {
          decision = ( await hook( { machine, command, state: top.state, frame: top } ) ) || CommandDecision.Run
        }
      }

      if ( decision === CommandDecision.Capture ) {
        if ( top && top.capture && !top.dropped && line.source ) {
          if ( this.memory.add( top, MemoryPool.Procedure, line.source.length + MemoryPerLine ) ) {
            top.capture.push( line.source )
          } else {
            this.dropFrame( top )
            this.outputFail( GGGFail.LimitExceeded, "out of memory" )
          }
        }
        return
      }
      if ( decision === CommandDecision.Skip ) {
        return
      }
      if ( decision === CommandDecision.Error ) {
        this.outputFail( GGGFail.StackError )
        return
      }

      const impl = this.commands[command]
      if ( impl ) {
        this.runningCommand = impl
        const state = this.commandState[command] = this.commandState[command] || {}

        // Room for a few steps per value: a subscript's steps and its reads.
        const { maxValues, maxWork } = this.limits
        // Under the work limit, so that a line stopped by its own values says so.
        const budget = {
          steps: Math.min( maxValues ? 4 * maxValues : Infinity, ( maxWork || Infinity ) * 0.75 ),
          meter: this.meter,
        }

        // A trailing O<id> is the universal request id: capture it here (and skip
        // dispatching it below) so the command never sees the id as data. O is
        // reserved for this -- no command uses O as an arg code.
        if ( line.args ) {
          for ( const arg of line.args ) {
            if ( arg.code === GGG.Okay && isDefined( arg.data ) ) {
              for ( const value of this.solve( arg.data, { solveStrings: false, budget } ) ) {
                if ( isNumber( value ) ) { this.requestId = Math.floor( value ); break }
              }
            }
          }
        }

        this.emit( MachineEvents.Line, { command, source: line.source, requestId: this.requestId } as LineEvent )

        await this.execCommandHook( Hooks.Command, { machine, command, state } )

        const { args } = line
        let values = 0
        if ( args ) {
          for ( const arg of args ) {
            const { code, data } = arg
            if ( code === GGG.Okay ) continue   // universal request id, captured above
            await this.execCommandHook( Hooks.Code, { machine, command, state, code } )

            if ( data || data === 0 ) {
              for ( const value of this.solve( data, { solveStrings: false, budget } ) ) {
                if ( maxValues && ++values > maxValues ) {
                  // The line stops unfinished (its End never runs), so the run stops too.
                  this.abortRun( GGGFail.LimitExceeded, "too many values" )
                  return
                }
                if ( this.meter.over ) return this.stopWork()
                const bytes = isString( value ) ? value.length + 24 : impl.keepsValues
                  // P and S are lists of any length that every buffer command keeps.
                  || code === GGG.Offset || code === GGG.Size ? 16 : 0
                if ( bytes && !this.memory.add( line, MemoryPool.Work, bytes ) ) {
                  this.abortRun( GGGFail.LimitExceeded, "out of memory" )
                  return
                }
                await this.execCommandHook( Hooks.Value, { machine, command, state, code, value } )
              }
            }
            await this.execCommandHook( Hooks.EndArg, { machine, command, state, code } )
          }
        }
        if ( this.meter.over ) return this.stopWork()
        await this.execCommandHook( Hooks.End, { machine, state, command } )
        this.stopWork()
      } else if ( !isBlankCommand( command ) ) {
        this.outputFail( GGGFail.CommandNotFound, gggMessage.CommandNotFound )
      }
    }
  }

  async execCommandHook( hook:Hooks, arg:HookArgs ) {
    const command = this.runningCommand
    if ( !command ) return
    const func = command[hook]
    if ( !func ) return
    await func( arg )
  }

  async run( code:ParseLinesArgs ) : Promise<Token[]> {
    const { queue } = this
    this.queueWork = 0            // fresh budget per host drive
    let lines = ParseLines( code )
    const { maxLines, maxLineLength } = this.limits
    const tooBig = ( maxLines && lines.length > maxLines )
      || ( maxLineLength && lines.some( line => ( line.source?.length || 0 ) > maxLineLength ) )
    if ( tooBig ) lines = []
    const result = new Promise<Token[]>( resolve => {
      const output : Token[] = []

      const onOutput = ( line:Token ) => output.push( line )

      queue.push( { callback: () => {
        this.on( MachineEvents.Output, onOutput )
      }, always: true } )
      if ( tooBig ) {
        // Refused whole: nothing of a program past the limits runs.
        queue.push( { callback: () => this.outputFail( GGGFail.LimitExceeded, "program too long" ), always: true } )
      }
      for ( const line of lines ) {
        queue.push( { line } )
      }
      queue.push( { callback: () => {
        this.off( MachineEvents.Output, onOutput )
        resolve( output )
      }, always: true } )
    })

    this.tick()
    return await result
  }
}

export type MachineHookArgs = HookArgs & {
  machine:Machine,
}
