
import { isNumber, isString, toInt } from "../common/util"
import { GGG, GGGFail, Hooks, Command, Commands, CommandDecision, ArgType, HookArgs } from "../ggg/Language"
import { MatrixRegisterDomain } from "../ggggx/Domains"
import { ProcedureRegisterDomain, TProcedure } from "./Domains"
import { MachineEvents, BlockEvent, PassEvent } from "../ggg/Machine"
import { linesMemory, MemoryPerObject, MemoryPool } from "../ggg/Memory"

const gggtxFlowPrefix = "T"

export enum gggtxCodes {
  BlockEnd = `${gggtxFlowPrefix}0`,
  Otherwise = `${gggtxFlowPrefix}1`,
  Conditional = `${gggtxFlowPrefix}9`,
  ProcedureInit = `${gggtxFlowPrefix}10`,
  ProcedureRun = `${gggtxFlowPrefix}11`,
  AsyncExport = `${gggtxFlowPrefix}12`,
  ProcedureRead = `${gggtxFlowPrefix}13`,
  ProcedureHeader = `${gggtxFlowPrefix}-10`,
  ProcedureLine = `${gggtxFlowPrefix}-13`,
  Label = `${gggtxFlowPrefix}20`,
  Jump = `${gggtxFlowPrefix}21`,
}

// --- Flow control: procedures via the command gate ---------------------
//
// T10 L"name" opens a capture frame; every following command is stored as raw
// source until the matching T0; T11 R"name" re-enqueues that source to run.
// R addresses a procedure everywhere (index or name); L only assigns a name.
// The frame carries a depth counter so a nested T10/T0 pair is captured as text
// rather than terminating the outer definition. The machine appends captured
// source to frame.capture (see Machine.execLine); this hook decides run vs
// capture vs skip and commits the body on close.

export { ProcedureRegisterDomain, TProcedure } from "./Domains"

type ProcedureRegister = {
  name?: string
  index?: number
  lines: string[]
}

// R addresses a procedure -- index or name, the one way to reach any register.
// L never selects; it only assigns a name (T10), mirroring G30.
const procedureRefHookValue = ( args:HookArgs ) => {
  const { state, code, value } = args
  if ( code === GGG.Register && ( isString( value ) || isNumber( value ) ) ) {
    state.procRef = value
  }
}

// Resolve through NamedList.get, which already handles a string name, a numeric
// string, and a number index -- and returns undefined for an unknown name rather
// than silently falling back to index 0.
const findProcedure = ( machine:any, ref:string|number|null|undefined ) => {
  if ( ref === null || ref === undefined ) return undefined
  return machine.getRegisterList( TProcedure ).get( ref ) as ProcedureRegister | undefined
}

// Commands that open a T0-terminated block. During capture, a nested opener
// bumps the frame depth so its matching T0 is captured rather than closing the
// outer frame.
const isBlockOpener = ( command:string ) =>
  command === gggtxCodes.ProcedureInit || command === gggtxCodes.Conditional

// Shared capture-frame gate (the T10/T9 Hooks.Stack brain). Captures every
// command into the frame body, tracking nested block depth; at the matching T0
// (depth 0) it runs onClose, pops the frame, and consumes the T0.
const captureGate = ( args:HookArgs, onClose:( machine:any, frame:any ) => void ) => {
  const { machine, command, frame } = args
  if ( command === gggtxCodes.BlockEnd ) {
    if ( ( frame.depth || 0 ) === 0 ) {
      if ( !frame.dropped ) onClose( machine, frame )
      machine.popFrame()
      return CommandDecision.Skip
    }
    frame.depth--
    return CommandDecision.Capture
  }
  if ( isBlockOpener( command ) ) {
    frame.depth = ( frame.depth || 0 ) + 1
  }
  return CommandDecision.Capture
}

const ProcedureInitCommand : Command = {
  description: "Define a procedure; capture following lines until T0",
  args: {
    [GGG.Register]: { description: "procedure to (re)define (index or name)", domain: ProcedureRegisterDomain },
    [GGG.Alias]: { description: "name to give the procedure", type: ArgType.String },
  },
  [Hooks.Command]: ( args ) => {
    args.state.procRef = null
    args.state.procName = null
  },
  [Hooks.Value]: ( args ) => {
    const { state, code, value } = args
    procedureRefHookValue( args )
    // L only ever assigns a name; it never selects.
    if ( code === GGG.Alias && isString( value ) ) state.procName = value
  },
  [Hooks.End]: ( args ) => {
    const { machine, state } = args
    const list = machine.getRegisterList( TProcedure )
    const name = state.procName
    // Select with R if given, else by the name being assigned -- so a bare
    // T10 L"p" still redefines "p" in place rather than stacking duplicates.
    let reg = findProcedure( machine, state.procRef )
    if ( !reg && name != null ) reg = list.named[name]
    // The name counts once, and the body when it closes.
    const bytes = MemoryPerObject + ( name ?? reg?.name ?? "" ).length
    const made = reg || { lines: [] } as ProcedureRegister
    if ( reg ) reg.lines = []                 // redefine overwrites silently
    if ( !machine.memory.charge( made, MemoryPool.Procedure, bytes ) ) {
      // No room for the procedure: fail, and pass over its body.
      machine.pushFrame( { command: ProcedureInitCommand, state: {}, capture: [], depth: 0, dropped: true } )
      machine.outputFail( GGGFail.LimitExceeded, "out of memory" )
      return
    }
    if ( !reg ) {
      reg = made
      list.add( reg, name != null ? { name } : undefined )
    } else {
      if ( name != null && reg.name !== name ) list.setItemName( reg, name )   // rename
    }
    machine.pushFrame( {
      command: ProcedureInitCommand,
      state: { reg },
      capture: [],
      depth: 0,
    } )
  },
  // Command gate: capture the body, commit it to the register at the close.
  [Hooks.Stack]: ( args ) => captureGate( args, ( machine, frame ) => {
    const { reg } = frame.state
    const lines = frame.capture
    // The body moves into the procedure, and its memory with it.
    machine.memory.release( frame )
    machine.memory.add( reg, MemoryPool.Procedure, linesMemory( lines ) - MemoryPerObject )
    reg.lines = lines
  } ),
}

// T9: the block combinator. With V it iterates the body once per value (writing
// each into offset P of the R register so the body can read it as $name/$index);
// otherwise it is a one-shot conditional (A = all values truthy, Y = any, N =
// none), whose block a T1 at its own depth splits: the lines before T1 run when
// the condition holds, the lines after it when it doesn't. The body is always
// captured first (so nested blocks compose).
// The A/Y/N condition shared by T9 and T21: A = all values truthy, Y = any,
// N = none. Each code given is ANDed with the others; a code not given is null.
const conditionArgs = {
  "A": { description: "only if all values are truthy", format: "comma-list:data;one-or-more" },
  "Y": { description: "only if any value is truthy", format: "comma-list:data;one-or-more" },
  "N": { description: "only if no value is truthy", format: "comma-list:data;one-or-more" },
}

const conditionReset = ( state:any ) => {
  state.condA = null
  state.condY = null
  state.condN = null
}

// Every number but 0 is truthy, and every text but the empty one.
const isTruthy = ( value:any ) : boolean =>
  isString( value ) ? value !== "" : isNumber( value ) && value !== 0

// Fold one value into the condition; true if the code was a condition code.
const conditionValue = ( state:any, code:string|undefined, value:any ) : boolean => {
  const truthy = isTruthy( value )
  if ( code === "A" ) state.condA = ( state.condA === null ? true : state.condA ) && truthy
  else if ( code === "Y" ) state.condY = ( state.condY === null ? false : state.condY ) || truthy
  else if ( code === "N" ) state.condN = ( state.condN === null ? true : state.condN ) && !truthy
  else return false
  return true
}

const conditionGiven = ( state:any ) =>
  state.condA !== null || state.condY !== null || state.condN !== null

const conditionHolds = ( state:any ) =>
  ( state.condA ?? true ) && ( state.condY ?? true ) && ( state.condN ?? true )

const ConditionalCommand : Command = {
  keepsValues: true,
  description: "Block combinator: V iterates, A/Y/N run once if a condition holds, T1 starts otherwise",
  args: {
    "A": { description: "run if all values are truthy", format: "comma-list:data;one-or-more" },
    "Y": { description: "run if any value is truthy", format: "comma-list:data;one-or-more" },
    "N": { description: "run if no value is truthy", format: "comma-list:data;one-or-more" },
    [GGG.Value]: { description: "iterate the body once per value", type: ArgType.Number, format: "comma-list:number;one-or-more" },
    [GGG.Register]: { description: "iteration matrix register (name or index)", domain: MatrixRegisterDomain },
    [GGG.Offset]: { description: "scalar offset in the iteration register", type: ArgType.Number },
  },
  [Hooks.Command]: ( args ) => {
    const { state } = args
    conditionReset( state )
    state.iterValues = []
    state.iterReg = undefined
    state.iterOffset = 0
  },
  [Hooks.Value]: ( args ) => {
    const { state, code, value } = args
    if ( conditionValue( state, code, value ) ) return
    if ( code === GGG.Value && typeof value === "number" ) state.iterValues.push( value )
    else if ( code === GGG.Register )
      // A whole number, as R is everywhere. NaN names nothing.
      state.iterReg = isNumber( value ) ? ( Number.isNaN( value ) ? -1 : toInt( value ) ) : value
    else if ( code === GGG.Offset && typeof value === "number" ) state.iterOffset = Math.trunc( value )
  },
  [Hooks.End]: ( args ) => {
    const { machine, state } = args
    const { requestId } = machine
    if ( state.iterValues.length ) {
      // Iteration mode.
      machine.emit( MachineEvents.Block, { requestId, ran: true, passes: state.iterValues.length } as BlockEvent )
      machine.pushFrame( {
        command: ConditionalCommand,
        state: {
          iter: true,
          values: state.iterValues.slice(),
          reg: state.iterReg,
          offset: state.iterOffset,
          requestId,
        },
        capture: [],
        depth: 0,
      } )
      const frame = machine.stack[machine.stack.length-1]
      if ( !machine.memory.charge( frame.state, MemoryPool.Work, state.iterValues.length * 16 ) ) {
        machine.dropFrame( frame )
        machine.outputFail( GGGFail.LimitExceeded, "out of memory" )
      }
      state.iterValues = []
      return
    }
    // Conditional mode.
    const bool = conditionGiven( state ) && conditionHolds( state )   // no condition → skip
    machine.emit( MachineEvents.Block, { requestId, ran: bool } as BlockEvent )
    machine.pushFrame( {
      command: ConditionalCommand,
      state: { iter: false, bool },
      capture: [],
      depth: 0,
    } )
  },
  [Hooks.Stack]: ( args ) => {
    const { command, frame } = args
    if ( command === gggtxCodes.Otherwise && !( frame.depth || 0 ) ) {
      // A repeat has no otherwise, and a block only one.
      if ( frame.state.iter || frame.state.split !== undefined ) return CommandDecision.Error
      frame.state.split = frame.capture.length
      return CommandDecision.Skip
    }
    return captureGate( args, closeConditional )
  },
}

const closeConditional = ( machine:any, frame:any ) => {
  const { state } = frame
  if ( state.iter ) {
    const { requestId } = state
    machine.enqueueLoop( state.values, frame.capture, state.reg, state.offset,
      ( pass, value ) => machine.emit( MachineEvents.Pass, { requestId, pass, value } as PassEvent ) )
  } else {
    const split = state.split ?? frame.capture.length
    const lines = state.bool ? frame.capture.slice( 0, split ) : frame.capture.slice( split )
    if ( lines.length ) machine.enqueueLines( lines )
  }
}

// --- Labels and jumps (T20 / T21) ---------------------------------------
//
// Both live inside a block: a procedure run, the half of a conditional that ran,
// one iteration pass, one async fire. T20 L"x" marks a place; T21 R"x" restarts
// the block and passes over its lines up to the first T20 L"x" at the block's
// own depth, then carries on from there. One rule covers jumping back and
// jumping ahead. Only depth-0 labels match, so a jump can never land inside a
// nested block. At the top level there is no block -- the stream keeps no lines
// to search -- so both fail.

const labelName = ( value:any ) : string|undefined =>
  ( isString( value ) || isNumber( value ) ) ? String( value ) : undefined

// The seek frame T21 leaves on the stack while the restarted block's lines
// replay. Everything is passed over except a T20 at depth 0, which runs so its
// own End can compare names (with the real parser: the gate only sees the
// command). Passed-over lines are free against the work budget.
const SeekCommand : Command = {
  description: "Passing over a block's lines to reach a T21 jump's label",
  [Hooks.Stack]: ( args ) => {
    const { command, frame } = args
    if ( command === gggtxCodes.BlockEnd ) {
      if ( frame.depth ) frame.depth--
      return CommandDecision.Skip
    }
    if ( isBlockOpener( command ) ) {
      frame.depth = ( frame.depth || 0 ) + 1
      return CommandDecision.Skip
    }
    if ( command === gggtxCodes.Label && !frame.depth ) return CommandDecision.Run
    return CommandDecision.Skip
  },
}

const LabelCommand : Command = {
  description: "Label: a place in the running block that T21 can jump to",
  args: {
    [GGG.Alias]: { description: "label name", type: ArgType.String },
  },
  [Hooks.Command]: ( args ) => { args.state.label = undefined },
  [Hooks.Value]: ( args ) => {
    if ( args.code === GGG.Alias ) args.state.label = labelName( args.value )
  },
  [Hooks.End]: ( args ) => {
    const { machine, state } = args
    if ( !machine.currentBlock ) {
      machine.outputFail( GGGFail.StackError )
      return
    }
    const top = machine.stack[machine.stack.length-1]
    if ( top && top.command === SeekCommand && state.label !== undefined && top.state.label === state.label ) {
      machine.popFrame()
    }
  },
}

const JumpCommand : Command = {
  description: "Jump to a label in the running block; A/Y/N make it conditional",
  args: {
    [GGG.Register]: { description: "label to jump to" },
    ...conditionArgs,
  },
  [Hooks.Command]: ( args ) => {
    conditionReset( args.state )
    args.state.label = undefined
  },
  [Hooks.Value]: ( args ) => {
    const { state, code, value } = args
    if ( conditionValue( state, code, value ) ) return
    if ( code === GGG.Register ) state.label = labelName( value )
  },
  [Hooks.End]: ( args ) => {
    const { machine, state } = args
    if ( !machine.currentBlock ) {
      machine.outputFail( GGGFail.StackError )
      return
    }
    if ( !conditionHolds( state ) ) return          // no condition → always jump
    if ( state.label === undefined ) {
      machine.outputFail( GGGFail.LabelNotFound )
      return
    }
    const frame = { command: SeekCommand, state: { label: state.label }, depth: 0, free: true }
    // Runs once the restarted block has replayed. A seek still on the stack
    // never met its label.
    const notFound = () => {
      const at = machine.stack.indexOf( frame )
      if ( at < 0 ) return
      machine.stack.splice( at, 1 )
      machine.outputFail( GGGFail.LabelNotFound )
    }
    if ( machine.restartBlock( notFound ) ) machine.pushFrame( frame )
  },
}

// T1, met outside a conditional's block: an otherwise with nothing to belong to.
const OtherwiseCommand : Command = {
  description: "Otherwise: inside a T9 conditional's block, the lines after it run when the condition doesn't hold",
  [Hooks.End]: ( { machine } ) => machine.outputFail( GGGFail.StackError ),
}

const ProcedureRunCommand : Command = {
  description: "Run a procedure",
  args: {
    [GGG.Register]: { description: "procedure to run (index or name)", domain: ProcedureRegisterDomain },
  },
  [Hooks.Command]: ( args ) => { args.state.procRef = null },
  [Hooks.Value]: procedureRefHookValue,
  [Hooks.End]: ( args ) => {
    const { machine, state } = args
    const reg = findProcedure( machine, state.procRef )
    if ( reg && reg.lines ) {
      machine.enqueueLines( reg.lines )
    } else {
      machine.outputFail( GGGFail.ProcedureNotFound )
    }
  },
}

// T12: export a procedure as asynchronous. The body is not run here -- it is
// handed to the machine's schedule, and the HOST runs it by calling poll(). That
// is how the language gets unbounded repetition without owning a loop: a runaway
// export consumes host ticks, which the host can simply stop granting, rather
// than spinning inside the parser.
const AsyncExportCommand : Command = {
  description: "Export a procedure to run asynchronously on the host's schedule",
  args: {
    [GGG.Register]: { description: "procedure to export (index or name)", domain: ProcedureRegisterDomain },
    [GGG.Size]: { description: "interval in milliseconds", type: ArgType.Number },
    [GGG.Repeat]: { description: "run count; omit for unbounded, 0 cancels", type: ArgType.Number },
  },
  [Hooks.Command]: ( args ) => {
    const { state } = args
    state.procRef = null
    state.asyncInterval = 0
    state.asyncCount = undefined
  },
  [Hooks.Value]: ( args ) => {
    const { state, code, value } = args
    procedureRefHookValue( args )
    if ( code === GGG.Size && typeof value === "number" ) state.asyncInterval = value
    else if ( code === GGG.Repeat && typeof value === "number" ) state.asyncCount = value
  },
  [Hooks.End]: ( args ) => {
    const { machine, state } = args
    const reg = findProcedure( machine, state.procRef )
    if ( !reg || !reg.lines ) {
      machine.outputFail( GGGFail.ProcedureNotFound )
      return
    }
    // Schedule under the register's own name so cancelling/rescheduling keys on
    // one identity regardless of whether R addressed it by index or by name.
    machine.scheduleProcedure( reg.name || String( reg.index ), reg, state.asyncInterval, state.asyncCount )
  },
}

// T13: read a procedure back as data, never as commands. The reply is one
// T-10 header (index, name, line count) and one T-13 record per body line,
// the stored line in a backtick string (V, last, to end of line) so it needs
// no escaping and cannot run when the reply is read. With no R, T13 lists
// every procedure as a T-10 header alone. Restoring a body is the client's
// call: wrap the V strings in T10 / T0 and send them.
const procedureHeader = ( reg:ProcedureRegister ) => {
  let line = `${gggtxCodes.ProcedureHeader} ${GGG.Register}${reg.index}`
  if ( reg.name ) line += ` ${GGG.Alias}${JSON.stringify( reg.name )}`
  return `${line} ${GGG.Size}${reg.lines.length}`
}

const ProcedureReadCommand : Command = {
  description: "Read a procedure back: a T-10 header and one T-13 line record per body line; no R lists them all",
  args: {
    [GGG.Register]: { description: "procedure to read (index or name); omit to list all", domain: ProcedureRegisterDomain },
  },
  responds: {
    [gggtxCodes.ProcedureHeader]: "Procedure header, one per procedure.",
    [gggtxCodes.ProcedureLine]: "One stored body line, as data.",
    "OK": "Procedure read.",
  },
  records: {
    [gggtxCodes.ProcedureHeader]: {
      description: "Describes one procedure.",
      args: {
        [GGG.Register]: { description: "Procedure index.", type: ArgType.Number },
        [GGG.Alias]: { description: "Procedure name, when it has one.", type: ArgType.String },
        [GGG.Size]: { description: "Number of body lines.", type: ArgType.Number },
      },
    },
    [gggtxCodes.ProcedureLine]: {
      description: "One stored line of a procedure body, as data.",
      args: {
        [GGG.Offset]: { description: "Line index in the body, from 0.", type: ArgType.Number },
        [GGG.Value]: { description: "The stored line (comments and outer spaces removed), in a backtick string.", type: ArgType.String },
      },
    },
  },
  [Hooks.Command]: ( args ) => { args.state.procRef = null },
  [Hooks.Value]: procedureRefHookValue,
  [Hooks.End]: ( args ) => {
    const { machine, state } = args
    if ( state.procRef === null ) {
      for ( const reg of machine.getRegisterList( TProcedure ).values() as ProcedureRegister[] ) {
        machine.output( procedureHeader( reg ) + GGG.End )
      }
      machine.outputOk()
      return
    }
    const reg = findProcedure( machine, state.procRef )
    if ( !reg || !reg.lines ) {
      machine.outputFail( GGGFail.ProcedureNotFound )
      return
    }
    machine.output( procedureHeader( reg ) + GGG.End )
    for ( const [ at, line ] of reg.lines.entries() ) {
      if ( !machine.work() ) return
      machine.output( `${gggtxCodes.ProcedureLine} ${GGG.Offset}${at} ${GGG.Value}${GGG.StringToEOL}${line}${GGG.End}` )
    }
    machine.outputOk()
  },
}

export const gggtxFlowCommands : Commands = {
  [gggtxCodes.BlockEnd]: {
    description: "End of block",
  },
  [gggtxCodes.Otherwise]: OtherwiseCommand,
  [gggtxCodes.Conditional]: ConditionalCommand,
  [gggtxCodes.ProcedureInit]: ProcedureInitCommand,
  [gggtxCodes.ProcedureRun]: ProcedureRunCommand,
  [gggtxCodes.AsyncExport]: AsyncExportCommand,
  [gggtxCodes.ProcedureRead]: ProcedureReadCommand,
  [gggtxCodes.Label]: LabelCommand,
  [gggtxCodes.Jump]: JumpCommand,
}

const gggtxCommands = {
  ...gggtxFlowCommands,
}

export default gggtxCommands
