//
// The TypeScript side of the fuzzer. Same framing as harness.cpp: a request is
// "<bytes> <polls>\n" + program, a reply "<out-bytes> <log-bytes>\n" + output +
// log. The log carries what this side alone can check (see `checks`).
//
// It runs in its own process because a synchronous endless loop in the machine
// can only be stopped from outside.
//
import KitchenSinkMachine from "../ts/KitchenSinkMachine"
import Format from "../ts/ggg/Format"
import { CxxMachineLimits } from "../ts/cxx/CxxLimits"

const POLL_TIMES = [ 0, 100, 1000, 5000 ]
const MAX_OUTPUT = 8 << 20

// The C++ limits, so that both engines refuse the same programs. maxValues has
// no C++ twin; it keeps its own default scaled to a small machine.
const limits = {
  maxQueue: CxxMachineLimits.maxQueue,
  maxAsync: CxxMachineLimits.maxAsync,
  maxRegisters: CxxMachineLimits.maxRegisters,
  maxRegisterSize: CxxMachineLimits.maxRegisterSize,
  maxValues: 0x10000,
}

async function runProgram( program:string, polls:number, byLine:boolean ) {
  const machine = new KitchenSinkMachine( { limits } )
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
  for ( let i = 0; i < polls; i++ ) await machine.poll( POLL_TIMES[i] )
  return { out, errors }
}

// eslint-disable-next-line @typescript-eslint/ban-types
const protoKeys = () => Object.getOwnPropertyNames( Object.prototype ).sort().join()
const cleanProto = protoKeys()

async function handle( program:string, polls:number ) {
  const { out, errors } = await runProgram( program, polls, false )
  const log = [ ...new Set( errors ) ]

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
