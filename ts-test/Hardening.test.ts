import { describe, expect, test } from "@jest/globals"
import Machine from "../ts/ggg/Machine"
import Format from "../ts/ggg/Format"
import PrintCommands from "../ts/gggpx/PrintCommands"
import { gggtxFlowCommands } from "../ts/gggtx/gggtxCommands"
import { GXCommands } from "../ts/ggggx/GXCommands"

// Bugs the fuzzer found that a conformance case can't express: they need a
// second machine, the host's own lines, or the exact failure.
async function run( program: string, limits?: any ) {
  const machine = new Machine( {
    commands: { ...PrintCommands, ...gggtxFlowCommands, ...GXCommands }, ...( limits && { limits } ),
  } )
  let out = ""
  machine.on( "output", ( text: any ) => { out += Format( text ) } )
  await machine.run( program )
  return out
}

describe( "Hardening", () => {
  test( "a name can't reach JavaScript's own properties", async () => {
    await run( "G30 L\"__proto__\" S2\nG30 L\"constructor\" S2\nT10 L\"__proto__\"\nT0" )
    expect( Object.keys( Object.prototype ) ).toEqual( [] )
    expect( ( {} as any ).index ).toBeUndefined()
    expect( await run( "G10 R\"constructor\"" ) ).toContain( "F5" )
    expect( await run( "T11 R\"toString\"" ) ).toMatch( /F\d/ )
  } )

  test( "an endless subscript stops with LimitExceeded", async () => {
    const out = await run( "G30 L\"r\" V1,2\nP10 V$r[0:∞]\nP10 X$r[0:∞]" )
    expect( out ).toMatch( /^OK F9; too many values$/m )
  } )

  test( "a line can still read a whole buffer of the largest size", async () => {
    const out = await run( "G30 L\"r\" S65536\nG30 L\"s\" V$r\nG30 L\"s\" V$r[0:]" )
    expect( out ).toBe( "OK\nOK\nOK\n" )
  } )

  test( "a reshape can't pass the size limit through an axis it keeps", async () => {
    const out = await run( "G30 L\"a\" S1,60000\nG30 L\"a\" S60000" )
    expect( out ).toContain( "F9; buffer too large" )
  } )

  test( "a queue overflow keeps the host's own lines", async () => {
    const out = await run( "T10 L\"p\"\nT11 R\"p\"\nT0\nT11 R\"p\"\nP10 V42" )
    expect( out ).toContain( "F2" )
    expect( out ).toContain( "V42" )
  } )

  test( "printed text can't forge a reply", async () => {
    const out = await run( "P13 A\"x\",10,79,75\nP13 A\"x\\nOK F1\"\nP13 A-1" )
    expect( out.split( "\n" ).filter( l => /^OK/.test( l ) ) ).toEqual( [ "OK", "OK", "OK" ] )
    expect( out ).toContain( ";x10,79,75\n" )
  } )
} )
