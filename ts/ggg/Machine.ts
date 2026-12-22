import { GGG, GGGFail, Hooks, Token, TokenArg, Command, Commands, HookArgs, CasedString, Primitive, CommandDecision } from "./Language"
import ParseLines, { ParseLinesArgs } from "./ParseLines"
import { EventEmitter } from "../common/events"
import { isArray, isNumber, isString, isBoolean, isDefined } from "../common/util"
import NamedList, { NamedListItem } from "./NamedList"
import { SolveOptions, Solve, SolveOverflow } from "./Solve"
import type { EnumDomain } from "./EnumRepository"

// One run of a body the machine queued: a procedure call, the half of a
// conditional that ran, one pass of an iteration, one async fire. Its lines are
// kept so the run can be restarted (T21 jumps). Host input belongs to no block:
// the stream keeps no lines to go back to.
export type Block = {
  lines:string[]
}

type QueueItem = {
  callback?: () => void
  line?: Token
  ref?: object
  // Enqueued by the MACHINE (a procedure body), not fed by the host. Only this
  // counts against the work budget, so the budget measures re-entrant work in
  // both engines: C++ feeds host input straight to parse(), so its counter
  // never sees it either.
  work?: boolean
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
}

export type LineEvent = { command:string, source?:string, requestId:number }
export type BlockEvent = { requestId:number, ran:boolean, passes?:number }
export type PassEvent = { requestId:number, pass:number, value:number }

export enum gggMessage {
  CommandNotFound = "Command not found",
}

// What a machine runs is bounded however it was written: a host may feed it any
// text. Each limit is live when set; the defaults (constructor) are finite.
export type MachineLimits = {
  // Buffers (Matrix registers) at once, and values in one buffer.
  maxRegisters?:number
  maxRegisterSize?:number
  // Machine-enqueued work per host drive (see tick).
  maxQueue?:number
  maxAsync?:number
  // Values solved for one line, across its arguments: ranges, sweeps and
  // references all count.
  maxValues?:number
  // Lines in one program handed to run(), and characters in one line.
  maxLines?:number
  maxLineLength?:number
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

import Matrix from "./Matrix"
import { FormatOkayNumber } from "./Format"


type MachineSolve = ( arg:Primitive|Primitive[], options? ) => Generator<number|string>

export default class Machine extends EventEmitter  {
  state:{ [key:string]:any } = {}

  limits:MachineLimits = {}
  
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
      maxValues: 0x400000,
      maxLines: 0x10000,
      maxLineLength: 0x10000,
      ...( props.limits || {} ),
    }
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
      this.emit( MachineEvents.Output, token )
    }
  }

  // Success return: the O<id> terminator. The id renders via FormatOkayNumber,
  // so the default id 1 still reads OK.
  outputOk( comment?:string ) {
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
          for ( let i = queue.length - 1; i >= this.queuePointer; i-- ) {
            if ( queue[i].line && queue[i].work ) queue.splice( i, 1 )
          }
          // A block the dropped work left open would swallow the next lines.
          this.stack.length = 0
          this.queueWork = 0
          this.outputFail( GGGFail.QueueOverflow )
          // queuePointer now addresses the next surviving item.
          continue
        }

        if ( line ) {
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
    return this.stack.pop()
  }

  // Splice parsed source lines into the queue so they run immediately after the
  // current item. Bounded by limits.maxQueue to keep recursion/queue growth in
  // check; on overflow the lines are dropped and a failure return is emitted.
  // The lines run as one block (see Block) unless the caller names the block.
  enqueueLines( lines:string[], block:Block = { lines } ) : boolean {
    const { queue, queuePointer, limits } = this
    const parsed = ParseLines( lines.join( GGG.End ) )
    const items:QueueItem[] = parsed.map( line => ( { line, work: true, block } ) )
    // Outstanding depth, not queue.length: consumed items are never removed from
    // the array (queuePointer just advances), so length is a lifetime total and
    // would cap a long session. Mirrors the C++ pending.size() check.
    if ( limits.maxQueue && ( queue.length - queuePointer ) + items.length > limits.maxQueue ) {
      this.outputFail( GGGFail.QueueOverflow )
      return false
    }
    queue.splice( queuePointer + 1, 0, ...items )
    return true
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
    for ( let i = queue.length - 1; i > this.queuePointer; i-- ) {
      if ( queue[i].block === block ) queue.splice( i, 1 )
    }
    if ( !this.enqueueLines( block.lines, block ) ) return false
    if ( after ) {
      let end = this.queuePointer + 1
      while ( queue[end] && queue[end].block === block ) end++
      // Tagged with the block, so a later restart drops it with the lines.
      queue.splice( end, 0, { callback: after, block } )
    }
    return true
  }

  // Stop the run: drop every line queued after the current one, close any open
  // block, and report why. For a limit gone past mid-line.
  abortRun( code:number, comment?:string ) {
    const { queue } = this
    for ( let i = queue.length - 1; i > this.queuePointer; i-- ) {
      if ( queue[i].line ) queue.splice( i, 1 )
    }
    this.stack.length = 0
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

  // Write a scalar at a flat offset in the iteration register, addressable by
  // name or index. An on-demand register is sized through that offset.
  setIterRegister( id:string|number, value:number, offset:number = 0 ) {
    const list = this.getRegisterList( Matrix )
    let reg = ( ( typeof id === "string" ) ? list.named[id] : list.list[id] ) as Matrix | undefined
    offset = Math.trunc( offset )
    if ( !reg ) {
      const size = Math.max( 1, offset + 1 )
      if ( !this.checkRegister( size, true ) ) return
      // Registers are dense, as for G30: a new one by index takes the next.
      if ( typeof id === "number" && id !== list.list.length ) {
        this.abortRun( GGGFail.BufferNotFound, "Buffer not found." )
        return
      }
      reg = new Matrix( { dim: [size], data: new Array( size ).fill( 0 ) } )
      list.add( reg, ( typeof id === "string" ) ? { name: id } : { index: id } )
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
    const bodyLines = ParseLines( body.join( GGG.End ) )
    const items:QueueItem[] = []
    values.forEach( ( value, pass ) => {
      // Each pass is its own block, so a jump restarts only the pass it is in
      // and the pass keeps its value.
      const block:Block = { lines: body }
      if ( onPass ) items.push( { callback: () => onPass( pass, value ) } )
      if ( id !== undefined ) {
        const regId = id
        const regOffset = offset
        items.push( { callback: () => this.setIterRegister( regId, value, regOffset ) } )
      }
      for ( const line of bodyLines ) {
        items.push( { line, work: true, block } )
      }
    } )
    if ( limits.maxQueue && ( queue.length - queuePointer ) + items.length > limits.maxQueue ) {
      this.outputFail( GGGFail.LoopOverflow )
      return
    }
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
    this.schedule.push( { name, body, interval, remaining: count } )
    return true
  }

  cancelProcedure( name:string ) {
    this.schedule = this.schedule.filter( entry => entry.name !== name )
  }

  // Fire every procedure whose interval has elapsed, and resolve once their
  // bodies have drained. Each due procedure fires AT MOST ONCE per poll: after a
  // long gap the next deadline is rebased on `now` rather than catching up, so a
  // late host cannot trigger a burst of queued bodies.
  async poll( now:number ) : Promise<number> {
    this.queueWork = 0            // fresh budget per host drive
    let fired = 0

    for ( const entry of this.schedule.slice() ) {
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
    }

    if ( fired ) await this.drain()
    return fired
  }

  // Resolve once everything currently queued has run. Same sentinel-callback
  // trick as run(): push a marker and wait for the queue to reach it.
  drain() : Promise<void> {
    return new Promise<void>( resolve => {
      this.queue.push( { callback: () => resolve() } )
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
      // The line stops unfinished (its End never runs), so the run stops too.
      this.abortRun( GGGFail.LimitExceeded, error.message )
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
        if ( top && top.capture && line.source ) top.capture.push( line.source )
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
        const { maxValues } = this.limits
        const budget = maxValues ? { steps: 4 * maxValues } : undefined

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
                await this.execCommandHook( Hooks.Value, { machine, command, state, code, value } )
              }
            }
            await this.execCommandHook( Hooks.EndArg, { machine, command, state, code } )
          }
        }
        await this.execCommandHook( Hooks.End, { machine, state, command } )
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
      }})
      if ( tooBig ) {
        // Refused whole: nothing of a program past the limits runs.
        queue.push( { callback: () => this.outputFail( GGGFail.LimitExceeded, "program too long" ) } )
      }
      for ( const line of lines ) {
        queue.push( { line } )
      }
      queue.push( { callback: () => {
        this.off( MachineEvents.Output, onOutput )
        resolve( output )
      }})
    })

    this.tick()
    return await result
  }
}

export type MachineHookArgs = HookArgs & {
  machine:Machine,
}
