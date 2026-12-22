import { describe, expect, jest, test } from '@jest/globals'
import Machine from "../ts/ggg/Machine"
import { Hooks } from "../ts/ggg/Language"
import { gggtxFlowCommands } from "../ts/gggtx/gggtxCommands"
import { GXCommands } from "../ts/ggggx/GXCommands"
import Format from "../ts/ggg/Format"

// Fast runs: a program runs straight through without a timer per line, so it
// finishes with the clock stopped.
describe( "Machine runs", () => {
  test( "a long program finishes without a timer", async () => {
    jest.useFakeTimers()
    try {
      const seen: unknown[] = []
      const machine = new Machine( {
        commands: { ...gggtxFlowCommands, B2: { [Hooks.Value]: ( { value } ) => { seen.push( value ) } } },
      } )
      const lines = Array.from( { length: 500 }, ( _, i ) => `B2 V${i}` )
      await machine.run( [ ...lines, "T9 V1:400\nB2 V1\nT0" ].join( "\n" ) )
      expect( seen ).toHaveLength( 900 )
    } finally {
      jest.useRealTimers()
    }
  } )
} )

// Every line run, kept: a host replaying a run rings each block in turn, an if
// that was checked and skipped included, and knows which time round each line
// of a repeat ran in.
describe( "Machine events", () => {
  test( "lines, blocks and passes, each with its request id", async () => {
    const machine = new Machine( { commands: { ...gggtxFlowCommands, B1: {} } } )
    const events: string[] = []
    machine.on( "line", ( e: any ) => events.push( `line ${e.command} O${e.requestId}` ) )
    machine.on( "block", ( e: any ) => events.push( `block O${e.requestId} ${e.ran ? "ran" : "skipped"}${e.passes ? ` x${e.passes}` : ""}` ) )
    machine.on( "pass", ( e: any ) => events.push( `pass O${e.requestId} #${e.pass} =${e.value}` ) )
    await machine.run( [
      "B1 O1",
      "T9 O2 V5:6",
      "B1 O3",
      "T0",
      "T9 O4 A0",
      "B1 O5",
      "T0",
    ].join( "\n" ) )
    expect( events ).toEqual( [
      "line B1 O1",
      "line T9 O2",
      "block O2 ran x2",
      "pass O2 #0 =5",
      "line B1 O3",
      "pass O2 #1 =6",
      "line B1 O3",
      "line T9 O4",
      "block O4 skipped",
    ] )
  } )
} )

// Limits that hold on any text: what a host feeds is bounded however it was
// written, and going past a limit stops the run with LimitExceeded (F9).
describe( "Machine limits", () => {
  async function run( program: string, limits = {} ) {
    const seen: unknown[] = []
    const machine = new Machine( {
      commands: { ...gggtxFlowCommands, ...GXCommands, B2: { [Hooks.Value]: ( { value } ) => { seen.push( value ) } } },
      limits,
    } )
    const out = ( await machine.run( program ) ).map( ( t ) => Format( t ).trim() )
    return { seen, out, machine }
  }
  const stopped = ( out: string[] ) => out.some( ( l ) => /^O\S*\s+F9\b/.test( l ) )

  test( "a range past maxValues stops the run, values and all", async () => {
    const { seen, out } = await run( "B2 V1:1000000000\nB2 V7", { maxValues: 100 } )
    expect( stopped( out ) ).toBe( true )
    expect( seen ).toHaveLength( 100 )
  } )

  test( "a repeat past maxValues runs nothing and leaves no block open", async () => {
    const { seen, out, machine } = await run( "T9 V1:1000000000\nB2 V1\nT0\nB2 V2", { maxValues: 100 } )
    expect( stopped( out ) ).toBe( true )
    expect( seen ).toEqual( [] )
    expect( machine.stack ).toHaveLength( 0 )
    await machine.run( "B2 V3" )
    expect( seen ).toEqual( [ 3 ] )
  } )

  test( "a buffer past maxRegisterSize is refused", async () => {
    const { out, machine } = await run( 'G30 L"big" S100000,100000', { maxRegisterSize: 1000 } )
    expect( stopped( out ) ).toBe( true )
    expect( machine.getMatrix( "big" ) ).toBeUndefined()
  } )

  test( "an iteration register is sized within maxRegisterSize", async () => {
    const { out, machine } = await run( 'T9 V1 R"it" P1000000000\nT0', { maxRegisterSize: 1000 } )
    expect( stopped( out ) ).toBe( true )
    expect( machine.getMatrix( "it" ) ).toBeUndefined()
  } )

  test( "buffers past maxRegisters are refused", async () => {
    const { out, machine } = await run( 'G30 L"a" S1\nG30 L"b" S1\nG30 L"c" S1', { maxRegisters: 2 } )
    expect( stopped( out ) ).toBe( true )
    expect( machine.getMatrix( "c" ) ).toBeUndefined()
    expect( machine.getMatrix( "b" ) ).toBeDefined()
  } )

  test( "a program past maxLines or maxLineLength runs nothing", async () => {
    const long = await run( "B2 V1\nB2 V2\nB2 V3", { maxLines: 2 } )
    expect( stopped( long.out ) ).toBe( true )
    expect( long.seen ).toEqual( [] )
    const wide = await run( `B2 V1\nB2 V${ "1,".repeat( 50 ) }1`, { maxLineLength: 40 } )
    expect( stopped( wide.out ) ).toBe( true )
    expect( wide.seen ).toEqual( [] )
  } )

  test( "the defaults are finite", () => {
    const { limits } = new Machine()
    for ( const key of [ "maxQueue", "maxAsync", "maxRegisters", "maxRegisterSize", "maxValues", "maxLines", "maxLineLength",
      "maxAxes", "maxWork", "maxMemory", "maxMatrixMemory", "maxProcedureMemory", "maxStreamMemory" ] ) {
      expect( Number.isFinite( ( limits as any )[ key ] ) ).toBe( true )
    }
  } )
} )
