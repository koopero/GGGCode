import { describe, expect, test } from "@jest/globals"
import KitchenSinkMachine from "../ts/KitchenSinkMachine"
import Matrix from "../ts/ggg/Matrix"
import Format from "../ts/ggg/Format"
import { MemoryPool } from "../ts/ggg/Memory"

function setup( limits:any = {}, commands:any = {} ) {
  const machine = new KitchenSinkMachine( { limits, commands } )
  const host = new Matrix( { dim: [4], data: [ 1, 2, 3, 4 ] } )
  machine.getRegisterList( Matrix ).add( host, "host" )
  let out = ""
  machine.on( "output", ( token:any ) => { out += Format( token ) } )
  const run = async ( program:string ) => { out = ""; await machine.run( program ); return out }
  return { machine, host, run }
}

const refused = "OK F9; out of memory\n"

describe( "memory limits", () => {
  test( "maxMatrixMemory stops new and larger buffers, and leaves the rest working", async () => {
    const { machine, run } = setup( { maxMatrixMemory: 2000 } )
    expect( await run( "G30 L\"a\" S100" ) ).toBe( "OK\n" )
    expect( await run( "G30 L\"b\" S200" ) ).toBe( refused )
    expect( await run( "G30 R\"a\" S200" ) ).toBe( refused )
    expect( await run( "G30 L\"c\" T\"UNorm8\" S200" ) ).toBe( "OK\n" )
    expect( await run( "T9 V1 R\"it\" P200\nT0" ) ).toBe( refused )
    expect( machine.getMatrix( "a" )!.size ).toBe( 100 )
    expect( machine.getMatrix( "b" ) ).toBeUndefined()
    expect( await run( "T10 L\"p\"\nP10 V7\nT0\nT11 R\"p\"" ) ).toBe( "V7\nOK\n" )
  } )

  test( "maxProcedureMemory refuses a body whole: none of it runs", async () => {
    const { run } = setup( { maxProcedureMemory: 1000 } )
    const body = "P10 V1\n".repeat( 50 )
    expect( await run( `T10 L"p"\nT9 A1\n${body}T0\nT0\nP10 V2` ) ).toBe( refused + "V2\nOK\n" )
    expect( await run( "T10 L\"q\"\nP10 V3\nT0\nT11 R\"q\"" ) ).toBe( "V3\nOK\n" )
  } )

  test( "a procedure's memory comes back when it is redefined", async () => {
    const { machine, run } = setup()
    await run( "T10 L\"p\"\nP10 V1\nT0" )
    const used = machine.memory.used()
    for ( let i = 0; i < 20; i++ ) await run( "T10 L\"p\"\nP10 V1\nT0\nT11 R\"p\"\nT9 V1:3\nP10 V1\nT0" )
    expect( machine.memory.used() ).toBe( used )
  } )

  test( "maxMemory bounds the pools together", async () => {
    const { machine, run } = setup( { maxMemory: 3000 } )
    await run( "G30 L\"a\" S300" )
    expect( await run( `T10 L"p"\n${"P10 V1\n".repeat( 20 )}T0` ) ).toBe( refused )
    expect( machine.memory.used() ).toBeLessThanOrEqual( 3000 )
  } )

  test( "maxStreamMemory bounds all streams together", async () => {
    const { machine, run } = setup( { maxStreamMemory: 2000 } )
    expect( await run( "S30 L\"a\" S100" ) ).toBe( "OK\n" )      // 800 and the objects
    expect( await run( "S30 L\"b\" S100" ) ).toBe( refused )
    expect( await run( "S30 L\"a\" S200" ) ).toBe( refused )     // old and new side by side
    expect( await run( "S30 L\"c\" T\"UNorm8\" S200" ) ).toBe( "OK\n" )
    expect( await run( "S1" ) ).toBe( "S-1; List streams\n; 0|\"a\": 0/100\n; 1|\"c\": 0/200\nOK\n" )
    expect( await run( "G30 L\"big\" S1000" ) ).toBe( "OK\n" )  // other pools are free
    const used = machine.memory.used( MemoryPool.Stream )
    for ( let i = 0; i < 20; i++ ) await run( "S30 L\"a\" S50\nS20 R\"a\" V1:9\nS30 L\"a\" S100" )
    expect( machine.memory.used( MemoryPool.Stream ) ).toBe( used )
    machine.reset()
    expect( machine.memory.used( MemoryPool.Stream ) ).toBe( 0 )
  } )

  test( "consumed lines are let go", async () => {
    const { machine, run } = setup()
    for ( let i = 0; i < 50; i++ ) await run( "P10 V1" )
    expect( machine.queue ).toHaveLength( 0 )
  } )
} )

describe( "reset", () => {
  test( "drops what programs made and restores the host's buffers", async () => {
    const { machine, host, run } = setup()
    await run( "G30 L\"mine\" S2\nG30 R\"host\" L\"gone\" S2,3\nG20 R\"gone\" V9\nT10 L\"p\"\nP10 V1\nT0\nT12 R\"p\" S0\nT10 L\"open\"" )
    expect( await run( "P10 V1" ) ).toBe( "" )           // swallowed by the open block
    machine.reset()
    expect( await run( "P10 V1" ) ).toBe( "V1\nOK\n" )
    expect( machine.getMatrix( "mine" ) ).toBeUndefined()
    expect( machine.getMatrix( "host" ) ).toBe( host )
    expect( host.dim ).toEqual( [ 4 ] )
    expect( host.read( 0 ) ).toBe( 9 )
    expect( await run( "T11 R\"p\"" ) ).toMatch( /F\d/ )
    expect( await machine.poll( 0 ) ).toBe( 0 )
    machine.reset()
    expect( machine.memory.used() ).toBe( 0 )
  } )

  test( "from an output listener it stops the run, which still resolves", async () => {
    const { machine, run } = setup()
    let printed = 0
    machine.on( "output", () => { if ( ++printed === 3 ) machine.reset() } )
    await run( "T10 L\"p\"\nP10 V1\nT11 R\"p\"\nT0\nT11 R\"p\"\nP10 V5" )
    expect( printed ).toBeLessThan( 6 )
    expect( await run( "T13" ) ).toBe( "OK\n" )
  } )

  test( "lines run right after the call are kept", async () => {
    let let_go = () => undefined as void
    const { machine } = setup( {}, { X1: { hookEnd: () => new Promise<void>( done => { let_go = done } ) } } )
    const first = machine.run( "X1\nP10 V1" )
    await new Promise( done => setTimeout( done, 5 ) )
    machine.reset()
    const second = machine.run( "P10 V2" )
    let_go()
    await first
    expect( ( await second ).map( Format ).join( "" ) ).toBe( "V2\nOK\n" )
  } )
} )
