import { describe, expect, test } from "@jest/globals"
import KitchenSinkMachine from "../ts/KitchenSinkMachine"
import Format from "../ts/ggg/Format"

function setup( props:any = {} ) {
  const machine = new KitchenSinkMachine( props )
  let out = ""
  machine.on( "output", ( token:any ) => { out += Format( token ) } )
  const run = async ( program:string ) => { out = ""; await machine.run( program ); return out }
  return { machine, run }
}

const refused = "OK F9; too much work\n"
const big = "G30 L\"k\" S20,20 V1 G1\nG30 L\"a\" S30,30 V1 G1\nG30 L\"d\" S30,30"

// Commands whose cost isn't in the length of their line.
const costly:[ string, string ][] = [
  [ "a large kernel", "G41 R\"a\" W\"d\" M\"k\"" ],
  [ "a fold over many axes", "G30 L\"s\" S2,2,2,2,2\nG30 L\"e\" S1,1,1,1,2\nG40 R\"s\" W\"e\" M0,9,0,9,0,9,0,9,0,9 F\"mean\"" ],
  [ "a write from far outside the buffer", "G20 R\"a\" P-2000000000 G1 V1" ],
  [ "a buffer read again and again", "T9 V1:100\nG10 R\"a\"\nT0" ],
  [ "long lines run again and again", `T10 L"p"\nP13 A"${"x".repeat( 9000 )}"\nT0\nT9 V1:100\nT11 R"p"\nT0` ],
  [ "a procedure that prints without end", "T10 L\"q\"\nP10 V0:900\nT11 R\"q\"\nT0\nT11 R\"q\"" ],
]

describe( "maxWork", () => {
  test.each( costly )( "stops %s, once, and the next line runs", async ( _, program ) => {
    const { run } = setup( { limits: { maxWork: 20000 } } )
    await run( big )
    const out = await run( program )
    expect( out.endsWith( refused ) ).toBe( true )
    expect( out.split( "F9" ) ).toHaveLength( 2 )
    expect( await run( "P10 V1" ) ).toBe( "V1\nOK\n" )
  } )

  test( "is for each of the host's lines, not all of them together", async () => {
    const { run } = setup( { limits: { maxWork: 2000 } } )
    expect( await run( "P13 V65:900\n".repeat( 20 ) ) ).not.toContain( "F9" )
  } )

  test( "the defaults leave room for ordinary images", async () => {
    const { run } = setup()
    await run( "G30 L\"a\" S64,64 V1 G1\nG30 L\"d\" S64,64\nG30 L\"k\" S5,5 V1 G1" )
    expect( await run( "G41 R\"a\" W\"d\" M\"k\"" ) ).toBe( "OK\n" )
  } )
} )

describe( "shouldStop", () => {
  test( "stops the running line when the host says so", async () => {
    let stop = false
    const { run } = setup( { shouldStop: () => stop } )
    await run( big )
    stop = true
    expect( await run( costly[0][1] ) ).toBe( "OK F9; stopped by the host\n" )
    stop = false
    expect( await run( costly[0][1] ) ).toBe( "OK\n" )
  } )

  test( "can reset the machine from the middle of a command", async () => {
    const { machine, run } = setup()
    await run( big )
    let asked = 0
    machine.shouldStop = () => { if ( ++asked === 3 ) machine.reset(); return false }
    expect( await run( `${costly[0][1]}\nP10 V1` ) ).toBe( "" )
    expect( asked ).toBe( 3 )
    expect( machine.memory.used() ).toBe( 0 )
    expect( await run( "G1\nP10 V2" ) ).toBe( "G-1; List buffers\nOK\nV2\nOK\n" )
  } )
} )

test( "a repeated write covers a buffer of more than a million cells", async () => {
  const { machine, run } = setup()
  expect( await run( "G30 L\"a\" S1100000 G1 V1" ) ).toBe( "OK\n" )
  expect( machine.getMatrix( "a" )!.read( 1099999 ) ).toBe( 1 )
} )
