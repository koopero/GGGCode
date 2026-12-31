//
// The TypeScript side of the fuzzer. Same framing as harness.cpp: a request is
// "<bytes> <polls>\n" + program, a reply "<out-bytes> <log-bytes>\n" + output +
// log. The log carries what this side alone can check (see `checks`).
//
// It runs in its own process because a synchronous endless loop in the machine
// can only be stopped from outside.
//
import KitchenSinkMachine from "../ts/KitchenSinkMachine"
import Matrix from "../ts/ggg/Matrix"
import Format from "../ts/ggg/Format"
import { CxxMachineLimits } from "../ts/cxx/CxxLimits"
import { boundStream, offerStream, streamEncoding, streamPull, streamPush } from "../ts/gggsx/StreamHost"

const POLL_TIMES = [ 0, 100, 1000, 5000 ]
// What the host pushes into the stream bound to "in" before each poll.
const PUSHES = [ "1,2.5 3\n", "K 4", "0G0a80 ,", "∅ 1. -7e-1\n" ]
const MAX_OUTPUT = 8 << 20

// The C++ limits, so that both engines refuse the same programs. maxValues has
// no C++ twin; it keeps its own default scaled to a small machine.
const limits = {
  maxQueue: CxxMachineLimits.maxQueue,
  maxAsync: CxxMachineLimits.maxAsync,
  maxRegisters: CxxMachineLimits.maxRegisters,
  maxRegisterSize: CxxMachineLimits.maxRegisterSize,
  maxValues: 0x10000,
  maxAxes: CxxMachineLimits.maxAxes,
  maxWork: CxxMachineLimits.maxWork,
  maxMemory: CxxMachineLimits.maxMemory,
  maxMatrixMemory: CxxMachineLimits.maxMatrixMemory,
  maxProcedureMemory: CxxMachineLimits.maxProcedureMemory,
  maxStreamMemory: CxxMachineLimits.maxStreamMemory,
  maxStream: CxxMachineLimits.maxStream,
}

function offerStreams( machine:KitchenSinkMachine ) {
  offerStream( machine, "in", "source" )
  offerStream( machine, "out", "sink" )
}

async function pollAll( machine:KitchenSinkMachine, polls:number ) {
  for ( let i = 0; i < polls; i++ ) {
    streamPush( machine, "in", PUSHES[i] )
    await machine.poll( POLL_TIMES[i] )
  }
}

// What the host reads from the stream bound to "out", as a P10 line.
function pulled( machine:KitchenSinkMachine ) {
  const stream = boundStream( machine, "out" )
  const bytes = streamPull( machine, "out" )
  if ( !stream || !bytes.length ) return ""
  const text = !stream.isText && streamEncoding( stream ) === "V"
  return `\nP10 V${text ? new TextDecoder().decode( bytes ).trim().replace( /\n/g, "," ) : bytes.join()}\n`
}

async function runProgram( program:string, polls:number, byLine:boolean ) {
  const machine = new KitchenSinkMachine( { limits } )
  offerStreams( machine )
  let out = ""
  const errors:string[] = []
  machine.on( "output", ( token:any ) => {
    if ( out.length < MAX_OUTPUT ) out += Format( token )
  } )
  machine.on( "fail", ( error:any ) => {
    const stack = String( error?.stack ?? error )
    const at = stack.split( "\n" ).find( l => /\/ts\//.test( l ) ) ?? ""
    errors.push( `throw: ${String( error?.message ?? error ).split( "\n" )[0]} @ ${at.trim().replace( /^at /, "" ).replace( /\(?\/.*\/ts\//, "(ts/" )}` )
  } )
  if ( byLine ) {
    for ( const line of program.split( "\n" ) ) await machine.run( line )
  } else {
    await machine.run( program )
  }
  await pollAll( machine, polls )
  return { out: out + pulled( machine ), errors }
}

// The machine's whole state as far as a program can see it (as in harness.cpp).
const PROBE = `P10 V1
G1
T13
T0
T1
T20 L"x"
G30 L"probe" S3 V1,2,3
P10 V$probe
G25 R"probe"
T10 L"probe"
P10 V7
T0
T11 R"probe"
T13
T9 V1,2 R"it"
P10 V$it
T0
G1
S1
S30 L"probe" S4 M"in"
S20 R"probe" V1,2
S10 R0
S25 R0 W"probe"
S8 R0 W"probe"
G10 R"probe"`

function hostMachine( limits:object ) {
  const machine = new KitchenSinkMachine( { limits } )
  offerStreams( machine )
  machine.getRegisterList( Matrix ).add( new Matrix( { dim: [4], data: [ 1, 2, 3, 4 ] } ), "host" )
  const run = { machine, out: "", resetAt: 0, asksLeft: 0 }
  machine.shouldStop = () => {
    if ( run.asksLeft && !--run.asksLeft ) machine.reset()
    return false
  }
  machine.on( "output", ( token:any ) => {
    run.out = ( run.out + Format( token ) ).slice( -0x10000 )
    if ( run.resetAt && !--run.resetAt ) machine.reset()
  } )
  return run
}

// The promises about limits: whatever a program does, it stays inside its
// memory, and a reset gives back a machine that can't be told from a new one.
async function checkLimits( program:string, polls:number ) {
  const log:string[] = []
  const used = hostMachine( { ...limits, maxMemory: 64 << 10, maxMatrixMemory: 32 << 10, maxProcedureMemory: 16 << 10, maxStreamMemory: 8 << 10, maxWork: 50000 } )
  const fresh = hostMachine( limits )
  await fresh.machine.run( PROBE )
  // Once to the end, once with a reset from inside the output, and once with
  // one from the middle of a command.
  for ( const [ resetAt, asksLeft ] of [ [ 0, 0 ], [ 1 + program.length % 5, 0 ], [ 0, 1 + program.length % 7 ] ] ) {
    used.resetAt = resetAt
    used.asksLeft = asksLeft
    await used.machine.run( program )
    await pollAll( used.machine, polls )
    if ( used.machine.memory.used() > 64 << 10 ) log.push( "limits: counted past the budget" )
    used.resetAt = 0
    used.asksLeft = 0
    used.machine.reset()
    if ( used.machine.memory.used() ) log.push( `reset: ${used.machine.memory.used()} bytes still counted` )
    used.out = ""
    await used.machine.run( PROBE )
    if ( used.out !== fresh.out ) log.push( `reset: not like a new machine: ${JSON.stringify( used.out )} new: ${JSON.stringify( fresh.out )}` )
    used.machine.reset()
  }
  return log
}

// eslint-disable-next-line @typescript-eslint/ban-types
const protoKeys = () => Object.getOwnPropertyNames( Object.prototype ).sort().join()
const cleanProto = protoKeys()

async function handle( program:string, polls:number ) {
  const { out, errors } = await runProgram( program, polls, false )
  const log = [ ...new Set( errors ), ...await checkLimits( program, polls ) ]

  // Feeding a program whole or a line at a time is the same program. Flow
  // budgets are per run(), so only programs with no block commands compare.
  // A run that hit a limit (F9) stops, and the next run() starts afresh.
  if ( !/T\s*[-+0-9]/i.test( program ) && !/ F9\b/.test( out ) ) {
    const lined = await runProgram( program, polls, true )
    if ( lined.out !== out ) log.push( "split: output differs when fed line by line" )
  }
  if ( protoKeys() !== cleanProto ) {
    log.push( "proto: the program changed Object.prototype" )
    reply( out, log.join( "\n" ) )
    process.exit( 3 )
  }
  return { out, log: log.join( "\n" ) }
}

function reply( out:string, log:string ) {
  const a = Buffer.from( out, "utf8" ), b = Buffer.from( log, "utf8" )
  process.stdout.write( Buffer.concat( [ Buffer.from( `${a.length} ${b.length}\n` ), a, b ] ) )
}

console.warn = () => undefined
process.on( "unhandledRejection", error => {
  process.stderr.write( `unhandledRejection: ${( error as any )?.stack ?? error}\n` )
  process.exit( 4 )
} )

let pending = Buffer.alloc( 0 )
let busy = false
async function pump() {
  if ( busy ) return
  busy = true
  for (;;) {
    const eol = pending.indexOf( 10 )
    if ( eol < 0 ) break
    const [ bytes, polls ] = pending.subarray( 0, eol ).toString().split( " " ).map( Number )
    if ( pending.length < eol + 1 + bytes ) break
    const program = pending.subarray( eol + 1, eol + 1 + bytes ).toString( "utf8" )
    pending = pending.subarray( eol + 1 + bytes )
    const { out, log } = await handle( program, polls )
    reply( out, log )
  }
  busy = false
}
process.stdin.on( "data", chunk => {
  pending = Buffer.concat( [ pending, chunk ] )
  pump()
} )
process.stdin.on( "end", () => process.exit( 0 ) )
