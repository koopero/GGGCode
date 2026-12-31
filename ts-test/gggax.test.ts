import Machine from "../ts/ggg/Machine"
import Matrix from "../ts/ggg/Matrix"
import Format, { FormatDecimals } from "../ts/ggg/Format"
import { GXCommands } from "../ts/ggggx/GXCommands"
import gggaxCommands from "../ts/gggax/gggaxCommands"

// Text commands beyond what cases/gggax.yaml covers: limits, memory, and what a
// host's own buffers do. Mirrored by test_text_commands in
// cxx/test-pio/test_ggg.cpp.

function setup( limits:any = {} ) {
  const machine = new Machine( { commands: { ...GXCommands, ...gggaxCommands }, limits } )
  let out = ""
  machine.on( "output", ( token:any ) => { out += Format( token ) } )
  const run = async ( program:string ) => { out = ""; await machine.run( program ); return out }
  const texts = ( name:string ) => machine.getMatrix( name )!.data
  return { machine, run, texts }
}

const long = ( length:number ) => "x".repeat( length )
const noMemory = "OK F9; out of memory\n"
const noWork = "OK F9; too much work\n"

describe( "FormatDecimals", () => {
  test( "rounds halves away from zero, on the exact value", () => {
    expect( [ 0.125, -0.125, 0.375, 2.5, 1.005 ].map( n => FormatDecimals( n, 2 ) ) )
      .toEqual( [ "0.13", "-0.13", "0.38", "2.50", "1.00" ] )
    expect( [ 0.5, 1.5, 2.5, 9.5, -99.5 ].map( n => FormatDecimals( n, 0 ) ) ).toEqual( [ "1", "2", "3", "10", "-100" ] )
  } )

  test( "never writes -0, and leaves what no digits can write", () => {
    expect( [ -0, -0.001, -0.4 ].map( n => FormatDecimals( n, 1 ) ) ).toEqual( [ "0.0", "0.0", "-0.4" ] )
    expect( [ Infinity, -Infinity, NaN, 1e21 ].map( n => FormatDecimals( n, 2 ) ) ).toEqual( [ "∞", "-∞", "∅", "1e+21" ] )
  } )
} )

describe( "text command limits", () => {
  test( "new text counts against maxMatrixMemory, and too much of it changes nothing", async () => {
    const { machine, run, texts } = setup( { maxMatrixMemory: 2000 } )
    await run( `G30 L"a" T"Text" S3 V"${long( 500 )}","b","c"` )
    const used = machine.memory.used()
    expect( await run( `A40 W"a" P1 V$a[0],$a[0]` ) ).toBe( "OK\n" )
    expect( machine.memory.used() ).toBe( used + 999 )
    expect( await run( `A42 W"a" V"x",$a[1],$a[1]` ) ).toBe( noMemory )
    expect( texts( "a" ) ).toEqual( [ long( 500 ), long( 1000 ), "c" ] )
    expect( machine.memory.used() ).toBe( used + 999 )
    expect( await run( `A41 W"a"` ) ).toBe( "OK\n" )      // empties it
    expect( machine.memory.used() ).toBe( used - 502 )
  } )

  test( "a big size is refused before anything is built", async () => {
    const { run, texts } = setup()
    await run( `G30 L"a" T"Text" V"keep"` )
    expect( await run( `A42 W"a" V"x" S1000000000 T"left"` ) ).toBe( noWork )
    expect( await run( `A42 W"a" V"x" S1e30 T"right" B"☃"` ) ).toBe( noWork )
    expect( texts( "a" ) ).toEqual( [ "keep" ] )
    const small = setup( { maxMemory: 100000 } )
    await small.run( `G30 L"a" T"Text" V"keep"` )
    expect( await small.run( `A42 W"a" V"x" S1000000 T"left"` ) ).toBe( noMemory )
    expect( await small.run( `A40 W"a" G1 V0:200 B"${long( 1000 )}"` ) ).toBe( noMemory )
    expect( small.texts( "a" ) ).toEqual( [ "keep" ] )
  } )

  test( "searching and comparing cost work by the characters looked at", async () => {
    const { run, texts } = setup( { maxWork: 20000 } )
    await run( `G30 L"a" T"Text" S2 V"${long( 4000 )}"` )
    await run( `G30 L"b" T"Text" S2 V"${long( 400 )}y"` )
    expect( await run( `A41 W"a" V$a[0] B$b[0]` ) ).toBe( noWork )
    expect( texts( "a" )[ 0 ] ).toBe( long( 4000 ) )
    await run( `G30 L"n" S200` )
    await run( `G30 L"many" T"Text" S200 G1 V"x"` )
    expect( await run( `A45 W"n" V$many B$many` ) ).toBe( "OK\n" )
    await run( `G20 R"many" G1 V"x","y"` )
    expect( await run( `A46 W"n" V$many B$many` ) ).toBe( "OK\n" )
    await run( `G30 L"all" T"Text" S201 G1 V"y"` )
    expect( await run( `A46 W"n" V$all B$all` ) ).toBe( "OK\n" )
    await run( `G20 R"all" G1 V"z"` )
    expect( await run( `A46 W"n" V$many B$all N7` ) ).toBe( noWork )
    expect( await run( `G10 R"n" S2` ) ).toBe( "G20 R2 P0 V0,0\nOK\n" )
  } )
} )

describe( "text commands on a host's buffers", () => {
  test( "a locked buffer takes answers, and a watcher sees them", async () => {
    const { machine, run } = setup()
    const host = new Matrix( { dim: [ 2 ], storage: "Text(8)", data: [ "a", "b" ] } )
    host.locked = true
    machine.getRegisterList( Matrix ).add( host, "host" )
    await run( `G25 R"host"` )
    expect( await run( `A42 W"host" V"a","new"` ) ).toBe( "OK\n" )
    expect( await run( `G25 R"host"` ) ).toBe( `G20 R0 P1 V"new"\nOK\n` )
  } )
} )
