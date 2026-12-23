import Machine from "../ggg/Machine"
import Matrix from "../ggg/Matrix"
import Format from "../ggg/Format"
import { Commands } from "../ggg/Language"
import { Subsystem, SUBSYSTEMS, StreamPush } from "./cases"
import { offerStream, streamPush, streamEnd } from "../gggsx/StreamHost"

//
// The canonical "golden" output producer. The TypeScript implementation is the
// reference: golden() runs a program through the TS Machine and renders its
// output exactly as the CLI does (ts/cli.ts: each output item through Format()
// and concatenated). The conformance corpus itself now lives in cases/*.yaml
// (loaded by ./cases.ts); golden() just turns a program into bytes.
//

// Union the command sets a case declares via `needs` (replaces the old hardcoded
// `{ ...PrintCommands, ...gggtxFlowCommands }`).
export function commandsFor( needs: Subsystem[] ): Commands {
  const commands: Commands = {}
  for ( const n of needs ) Object.assign( commands, SUBSYSTEMS[ n ] )
  return commands
}

// Normalize trailing newlines so a terminal "\n" after the OK line (which the
// C++ machine emits but the TS reference does not) is not treated as a diff.
export function normalizeOutput( output: string ): string {
  return output.replace( /\n+$/, "" )
}

// The fixed register fixtures every case runs against, in add order (so R index
// matches: r=0, m=1, bs=2, bd=3, i=4, then the convolve registers k=5 ... cd=11, then the map registers t3=12, q=13).
// Exported so the docs renderer can draw the same
// source/shape it knows the cases were authored against, without re-running.
//   r  = [10,20,30] (1-D) for $r reference cases
//   m  = 2x3 matrix for offset references ($m@[...]) where the shape matters
//   bs = 3x3 [1..9] blit source; bd = 3x3 zeroed blit destination (read back via G10)
//   i  = [2,0,1] (1-D) small indices, for references inside subscripts ($r[$i[0]])
//   k / kx / ky / k1 = zeroed 3x3 / [3] / [1,3] / [1] convolve kernels, filled by
//        G20 in each case (the C++ machine has no G30 to create registers)
//   bt = zeroed 3x3 scratch (a separable pass's intermediate)
//   cs / cd = zeroed 2x3 channel source / destination (D1: 2 channels x 3 cells)
//   t3 = [2,3,3] map table: 2 channels over 3x3, channel 0 = 1+x+3y, channel 1 =
//        ten times that (a per-channel 2-D table, or one 3-D table under T3)
//   q  = zeroed [4,3] source: 4 channels x 3 cells (2 channels x 2 lookup values)
export const FIXTURES: { name: string, dim: number[], data: number[] }[] = [
  { name: "r", dim: [3], data: [10, 20, 30] },
  { name: "m", dim: [2, 3], data: [10, 11, 12, 13, 14, 15] },
  { name: "bs", dim: [3, 3], data: [1, 2, 3, 4, 5, 6, 7, 8, 9] },
  { name: "bd", dim: [3, 3], data: [0, 0, 0, 0, 0, 0, 0, 0, 0] },
  { name: "i", dim: [3], data: [2, 0, 1] },
  { name: "k", dim: [3, 3], data: [0, 0, 0, 0, 0, 0, 0, 0, 0] },
  { name: "kx", dim: [3], data: [0, 0, 0] },
  { name: "ky", dim: [1, 3], data: [0, 0, 0] },
  { name: "k1", dim: [1], data: [0] },
  { name: "bt", dim: [3, 3], data: [0, 0, 0, 0, 0, 0, 0, 0, 0] },
  { name: "cs", dim: [2, 3], data: [0, 0, 0, 0, 0, 0] },
  { name: "cd", dim: [2, 3], data: [0, 0, 0, 0, 0, 0] },
  { name: "t3", dim: [2, 3, 3], data: [1, 10, 2, 20, 3, 30, 4, 40, 5, 50, 6, 60, 7, 70, 8, 80, 9, 90] },
  { name: "q", dim: [4, 3], data: [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0] },
]

function applyPush( machine: Machine, push: StreamPush ) {
  if ( push.bytes !== undefined ) {
    const bytes = Uint8Array.from( push.bytes.match( /../g ) || [], h => parseInt( h, 16 ) )
    streamPush( machine, push.source, bytes )
  }
  if ( push.text !== undefined ) streamPush( machine, push.source, push.text )
  if ( push.end ) streamEnd( machine, push.source )
}

export function setupFixtures( machine: Machine ): void {
  const registers = machine.getRegisterList( Matrix )
  for ( const { name, dim, data } of FIXTURES ) {
    registers.add( new Matrix( { dim, data: [ ...data ] } ), { name } )
  }
}

// `polls` are host clock times to call poll() at once the program has run, which
// is how async procedures (T12) get driven -- the machine has no clock of its
// own, so the corpus supplies one and the result stays deterministic.
export async function golden( program: string, needs: Subsystem[], polls: number[] = [], pushes: StreamPush[] = [] ): Promise<string> {
  const machine = new Machine( { commands: commandsFor( needs ) } )
  setupFixtures( machine )
  for ( const push of pushes ) offerStream( machine, push.source, "source" )
  let out = ""
  const onOutput = ( line: any ) => { out += Format( line ) }
  machine.on( "output", onOutput )
  await machine.run( program )
  // Host pushes land just before the first poll at their time, in order.
  const pending = pushes.slice()
  for ( const now of polls ) {
    for ( let i = 0; i < pending.length; ) {
      if ( pending[i].at === now ) applyPush( machine, pending.splice( i, 1 )[0] )
      else i++
    }
    await machine.poll( now )
  }
  machine.off( "output", onOutput )
  return normalizeOutput( out )
}
