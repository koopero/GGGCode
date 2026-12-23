//
// The list of bugs already found (known.yaml): replayed by --known, and used to
// keep the search off differences they explain.
//
import { readFileSync } from "fs"
import { resolve } from "path"
import { parse } from "yaml"
import { Kind } from "./oracle"

export type Known = {
  id:string, severity:string, side:string, title:string, program:string, expect:Kind, cause:string, avoid?:string[]
}

// "{text x 5}" in a program is that text five times over.
const expand = ( program:string ) => program.replace( /\{(.+?) x (\d+)\}/g, ( _, text, n ) => text.repeat( Number( n ) ) )

export function loadKnown():Known[] {
  const list = parse( readFileSync( resolve( __dirname, "known.yaml" ), "utf8" ) ) as Known[]
  return list.map( k => ( { ...k, program: expand( k.program ) } ) )
}

export function explainedBy( known:Known[] ) {
  const patterns = known.flatMap( k => ( k.avoid ?? [] ).map( a => new RegExp( a, "i" ) ) )
  return ( lines:string[] ) => lines.some( line => patterns.some( p => p.test( line ) ) )
}
