import { describe, expect, test } from "@jest/globals"
import Machine from "../ts/ggg/Machine"
import Format from "../ts/ggg/Format"
import { GXCommands } from "../ts/ggggx/GXCommands"
import gggsxCommands, { Stream, TStream } from "../ts/gggsx/gggsxCommands"
import {
  offerStream, boundStream, streamPush, streamEnd, streamPull, StreamEvents,
} from "../ts/gggsx/StreamHost"

// Host binding (docs/gggsx.md#host-binding): what the conformance cases can't
// reach, because they only push into sources and only see protocol output.

function machine() {
  const m = new Machine( { commands: { ...GXCommands, ...gggsxCommands } } )
  offerStream( m, "in", "source" )
  offerStream( m, "out", "sink" )
  return m
}

async function run( m:Machine, program:string ) {
  const out = await m.run( program )
  return out.map( t => Format( t ) ).join( "" )
}

const values = ( m:Machine, name:string ) => boundStream( m, name )!.peek()
const bytes = ( ...b:number[] ) => Uint8Array.from( b )

describe( "sources", () => {
  test( "a refused push leaves the decoder as it was", async () => {
    const m = machine()
    await run( m, 'S30 L"s" M"in" S2' )
    expect( streamPush( m, "in", "1,2" ) ).toBe( true )   // 1 read; "2" waits
    expect( values( m, "in" ) ).toEqual( [ 1 ] )
    expect( streamPush( m, "in", "3,4," ) ).toBe( false )  // 23 and 4: no room for two
    expect( values( m, "in" ) ).toEqual( [ 1 ] )
    await run( m, 'S15 R"s"' )
    expect( streamPush( m, "in", "3,4," ) ).toBe( true )   // the waiting "2" joins "3"
    expect( values( m, "in" ) ).toEqual( [ 23, 4 ] )
  } )

  test( "a UTF-8 character split across pushes waits for its second byte", async () => {
    const m = machine()
    await run( m, 'S30 L"s" M"in" S8' )
    const pi = new TextEncoder().encode( "π," )               // cf 80 2c
    expect( streamPush( m, "in", pi.subarray( 0, 1 ) ) ).toBe( true )
    expect( streamPush( m, "in", pi.subarray( 1 ) ) ).toBe( true )
    expect( values( m, "in" )[0] ).toBeCloseTo( Math.PI )
  } )

  test( "decimal tokens that are not numbers are skipped", async () => {
    const m = machine()
    await run( m, 'S30 L"s" M"in" S8' )
    streamPush( m, "in", "1 abc 0X10\nK -.5e1 1. 1.e1 0G0a0b " )
    expect( values( m, "in" ) ).toEqual( [ 1, 16, 1, -5, 1, 10, 10, 11 ] )
  } )

  test( "a number array goes in as values, whatever the encoding", async () => {
    const m = machine()
    await run( m, 'S30 L"s" M"in" E"0H" S8' )
    streamPush( m, "in", [ 300, -1 ] )
    expect( values( m, "in" ) ).toEqual( [ 300, -1 ] )
  } )

  test( "storage applies to host pushes as to S20", async () => {
    const m = machine()
    await run( m, 'S30 L"s" M"in" T255 E"0G" S8' )
    streamPush( m, "in", bytes( 7, 200 ) )
    expect( values( m, "in" ) ).toEqual( [ 7, 200 ] )
  } )

  test( "a push or end with nothing bound is refused", () => {
    const m = machine()
    expect( streamPush( m, "in", bytes( 1 ) ) ).toBe( false )
    expect( streamEnd( m, "in" ) ).toBe( false )
  } )

  test( "end reads a waiting number and marks the stream ended", async () => {
    const m = machine()
    await run( m, 'S30 L"s" M"in" S8' )
    streamPush( m, "in", "5,6" )
    expect( streamEnd( m, "in" ) ).toBe( true )
    expect( values( m, "in" ) ).toEqual( [ 5, 6 ] )
    expect( boundStream( m, "in" )!.ended ).toBe( true )
    expect( streamPush( m, "in", "7," ) ).toBe( false )
  } )
} )

describe( "sinks", () => {
  test( "decimal: one value per line, and pulling drains", async () => {
    const m = machine()
    await run( m, 'S30 L"o" M"out" S8\nS20 R"o" V1,0.5,-2' )
    expect( new TextDecoder().decode( streamPull( m, "out" ) ) ).toBe( "1\n0.5\n-2\n" )
    expect( boundStream( m, "out" )!.available ).toBe( 0 )
  } )

  test( "0G and 0H: one byte per value, floored and clamped", async () => {
    const m = machine()
    await run( m, 'S30 L"o" M"out" E"0G" S8\nS20 R"o" V1,200,300,-5,2.7' )
    expect( streamPull( m, "out" ) ).toEqual( bytes( 1, 200, 255, 0, 2 ) )
    await run( m, 'S30 L"o" E"0H"\nS20 R"o" V0,0.5,1,2' )
    expect( streamPull( m, "out" ) ).toEqual( bytes( 0, 127, 255, 255 ) )
  } )

  test( "0I and 0J: two values per byte; an odd last value waits for its pair", async () => {
    const m = machine()
    await run( m, 'S30 L"o" M"out" E"0I" S8\nS20 R"o" V5,10,15' )
    expect( streamPull( m, "out" ) ).toEqual( bytes( 0x5a ) )
    expect( values( m, "out" ) ).toEqual( [ 15 ] )
    await run( m, 'S20 R"o" V0' )
    expect( streamPull( m, "out" ) ).toEqual( bytes( 0xf0 ) )
    await run( m, 'S30 L"o" E"0J"\nS20 R"o" V1,0.5' )
    expect( streamPull( m, "out" ) ).toEqual( bytes( 0xf7 ) )
  } )

  test( "pull takes at most max values", async () => {
    const m = machine()
    await run( m, 'S30 L"o" M"out" E"0G" S8\nS20 R"o" V1,2,3' )
    expect( streamPull( m, "out", 2 ) ).toEqual( bytes( 1, 2 ) )
    expect( streamPull( m, "out" ) ).toEqual( bytes( 3 ) )
  } )

  test( "a push into a sink emits a Sink event", async () => {
    const m = machine()
    const seen:string[] = []
    m.on( StreamEvents.Sink, ( { name } ) => seen.push( name ) )
    await run( m, 'S30 L"o" M"out" S8\nS20 R"o" V1\nS20 R"o" G1' )
    expect( seen ).toEqual( [ "out" ] )   // ending with no values pushes nothing
  } )
} )

describe( "binding", () => {
  test( "a name holds one stream: binding it again moves it", async () => {
    const m = machine()
    await run( m, 'S30 L"a" M"in" S4\nS30 L"b" M"in" S4' )
    expect( boundStream( m, "in" )!.name ).toBe( "b" )
    streamPush( m, "in", [ 1 ] )
    expect( await run( m, 'S10 R"a"\nS10 R"b"' ) ).toBe( "OK\nS20 R1 V1\nOK\n" )
  } )

  test( "S30 without M keeps the binding", async () => {
    const m = machine()
    await run( m, 'S30 L"s" M"in" S4\nS30 L"s" S8' )
    expect( boundStream( m, "in" )!.capacity ).toBe( 8 )
  } )

  test( "binding emits a Bind event with the kind", async () => {
    const m = machine()
    const seen:any[] = []
    m.on( StreamEvents.Bind, ( { name, kind } ) => seen.push( [ name, kind ] ) )
    await run( m, 'S30 L"o" M"out" S4' )
    expect( seen ).toEqual( [ [ "out", "sink" ] ] )
  } )
} )

describe( "exact bytes", () => {
  test( "every byte comes back out of a normalized stream as it went in", async () => {
    const all = Uint8Array.from( { length: 256 }, ( _, i ) => i )
    for ( const [ encoding, storage ] of [ [ "0H", "UNorm8" ], [ "0H", "Array" ], [ "0J", "Array" ], [ "0G", "Uint8" ] ] ) {
      const m = machine()
      m.limits.maxStream = 512
      await run( m, `S30 L"s" M"in" S512 T"${storage}" E"${encoding}"` )
      expect( streamPush( m, "in", all ) ).toBe( true )
      expect( [ ...streamPull( m, "in" ) ] ).toEqual( [ ...all ] )
    }
  } )
} )

test( "a sink rounds as S10 E does: 3/255 printed with 6 digits is still 3", async () => {
  const m = machine()
  await run( m, 'S30 L"o" M"out" E"0H" S8\nS20 R"o" V0.0117647' )
  expect( await run( m, 'S10 R"o" E"0H"' ) ).toBe( "S20 R0 V0H03\nOK\n" )
  expect( streamPull( m, "out" ) ).toEqual( bytes( 3 ) )
} )

describe( "limits and reset", () => {
  test( "a stream of text takes lines, strings and an array of strings", async () => {
    const m = machine()
    await run( m, 'S30 L"s" M"in" S4 T"Text" E"0G"' )
    const stream = boundStream( m, "in" )!
    const snowman = new TextEncoder().encode( "\uFEFF☃\r\nb" )
    expect( streamPush( m, "in", snowman.subarray( 0, 4 ) ) ).toBe( true )     // mid-character
    expect( stream.peekText() ).toEqual( [] )
    expect( streamPush( m, "in", snowman.subarray( 4 ) ) ).toBe( true )
    expect( stream.peekText() ).toEqual( [ "\uFEFF☃" ] )
    expect( streamPush( m, "in", "1\n2\n3\n4\n" ) ).toBe( false )             // four into three
    expect( streamPush( m, "in", [ "x\ny", "" ] ) ).toBe( true )
    expect( streamPush( m, "in", [ 1 ] ) ).toBe( false )
    expect( streamEnd( m, "in" ) ).toBe( true )                               // "b" was waiting
    expect( stream.peekText() ).toEqual( [ "\uFEFF☃", "x\ny", "", "b" ] )
    expect( stream.peek() ).toEqual( [] )
    await run( m, 'S30 L"n" M"in" S4' )
    expect( streamPush( m, "in", [ "a" ] ) ).toBe( false )
  } )

  test( "a line that never ends is not kept for ever", async () => {
    const m = machine()
    m.limits.maxLineLength = 100
    await run( m, 'S30 L"s" M"in" S4 T"Text"\nS30 L"t" M"out" S4 T"Text(5)"' )
    for ( let i = 0; i < 50; i++ ) streamPush( m, "in", "x".repeat( 40 ) )
    expect( boundStream( m, "in" )!.pendingText.length ).toBeLessThan( 110 )
    streamPush( m, "in", "\n" + "y".repeat( 100 ) + "\nshort\n" )
    expect( boundStream( m, "in" )!.peekText() ).toEqual( [ "y".repeat( 100 ), "short" ] )
  } )

  test( "a sink gives a line for each text, and drains", async () => {
    const m = machine()
    let told = 0
    m.on( StreamEvents.Sink, () => told++ )
    await run( m, 'S30 L"o" M"out" S4 T"Text"\nS20 R"o" V"Lamp","","Grüße"\nS20 R"o" V5\nS20 R"o"' )
    expect( told ).toBe( 1 )
    expect( new TextDecoder().decode( streamPull( m, "out", 2 ) ) ).toBe( "Lamp\n\n" )
    expect( new TextDecoder().decode( streamPull( m, "out" ) ) ).toBe( "Grüße\n" )
    expect( streamPull( m, "out" ).length ).toBe( 0 )
  } )

  test( "texts count against the stream limit until they are drained", async () => {
    const m = machine()
    await run( m, 'S30 L"s" M"in" S4 T"Text"' )
    const empty = m.memory.used()
    await run( m, 'S20 R"s" V"12345678","é"' )
    expect( m.memory.used() ).toBe( empty + 10 )
    await run( m, 'S15 R"s" S1' )
    expect( m.memory.used() ).toBe( empty + 2 )
    m.limits.maxStreamMemory = empty + 5
    expect( await run( m, 'S20 R"s" V"1234"' ) ).toBe( "OK F9; out of memory\n" )
    expect( streamPush( m, "in", "1234\n" ) ).toBe( false )
    expect( streamPush( m, "in", "123\n" ) ).toBe( true )
    expect( boundStream( m, "in" )!.peekText() ).toEqual( [ "é", "123" ] )
    await run( m, 'S30 R"s"' )
    expect( m.memory.used() ).toBe( empty )
    m.reset()
    expect( m.memory.used() ).toBe( 0 )
  } )

  test( "S10 starts a new line before one gets too long, and the lines replay", async () => {
    const m = machine()
    const text = "x".repeat( 1500 )
    await run( m, `S30 L"s" S8 T"Text"\nS20 R"s" V"${text}","${text}","${text}","","${"y".repeat( 5000 )}","z"` )
    const lines = ( await run( m, 'S10 R"s"' ) ).split( "\n" ).filter( l => l.startsWith( "S20" ) )
    expect( lines.map( l => l.length ) ).toEqual( [ 8 + 2 * 1502 + 1, 8 + 1502 + 1 + 2, 8 + 5002, 8 + 3 ] )
    await run( m, "S30 R0\n" + lines.join( "\n" ) )
    expect( ( m.getRegisterList( TStream ).list[0] as Stream ).peekText() )
      .toEqual( [ text, text, text, "", "y".repeat( 5000 ), "z" ] )
  } )

  test( "a peek counts the texts it copies", async () => {
    const m = machine()
    await run( m, 'G30 L"w" T"Text" S2\nS30 L"s" S4 T"Text"\nS20 R"s" V"12345678","abc"' )
    const before = m.memory.used()
    await run( m, 'S25 R"s" W"w"' )
    expect( m.memory.used() ).toBe( before + 11 )
    m.limits.maxMatrixMemory = 1
    await run( m, 'S15 R"s"\nS20 R"s" V"a","b"\nS25 R"s" W"w"' )               // shorter: always fits
    expect( await run( m, 'S20 R"s" V"longer"\nS25 R"s" W"w" P1' ) ).toBe( "OK\nOK F9; out of memory\n" )
    expect( await run( m, 'G10 R"w"' ) ).toContain( 'V"a","b"' )
  } )

  test( "reset drops streams and unbinds them, and the host's offers stay", async () => {
    const m = machine()
    await run( m, 'S30 L"s" M"in" S8\nS30 L"o" M"out" S8\nS20 R"s" V1,2' )
    m.reset()
    expect( m.memory.used() ).toBe( 0 )
    expect( boundStream( m, "in" ) ).toBeUndefined()
    expect( streamPush( m, "in", "1," ) ).toBe( false )
    expect( streamEnd( m, "in" ) ).toBe( false )
    expect( streamPull( m, "out" ).length ).toBe( 0 )
    expect( await run( m, "S1" ) ).toBe( "S-1; List streams\nOK\n" )
    expect( await run( m, 'S30 L"t" M"in" S4' ) ).toBe( "OK\n" )
    expect( streamPush( m, "in", "7," ) ).toBe( true )
    expect( values( m, "in" ) ).toEqual( [ 7 ] )
  } )

  test( "a bind listener may reset the machine", async () => {
    const m = machine()
    let resets = 1
    m.on( StreamEvents.Bind, () => { if ( resets-- > 0 ) m.reset() } )
    await run( m, 'S30 L"s" M"in" S8\nS20 R"s" V1' )
    expect( boundStream( m, "in" ) ).toBeUndefined()
    expect( m.memory.used() ).toBe( 0 )
    expect( await run( m, 'S30 L"s" M"in" S8' ) ).toBe( "OK\n" )
  } )

  test( "copying a stream is work", async () => {
    const m = machine()
    await run( m, 'G30 L"w" S200\nS30 L"s" S200\nS20 R"s" VK:200' )
    m.limits.maxWork = 100
    for ( const line of [ 'S25 R"s" W"w"', 'S10 R"s"', 'S30 L"t" S200' ] )
      expect( await run( m, line ) ).toBe( "OK F9; too much work\n" )
    expect( await run( m, 'S10 R"s" S2' ) ).toBe( "S20 R0 V1,2\nOK\n" )
    expect( await run( m, 'G10 R"w" S2' ) ).toBe( "G20 R0 P0 V0,0\nOK\n" )
  } )

  test( "a name can't put a line of its own in S1's reply", async () => {
    const m = machine()
    expect( await run( m, 'S30 L"a\\nP10 V5" S2\nS1' ) ).toBe( 'OK\nS-1; List streams\n; 0|"a\\nP10 V5": 0/2\nOK\n' )
  } )
} )
