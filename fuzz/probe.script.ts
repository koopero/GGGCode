//
// Run programs (blocks separated by a "---" line on stdin) through both
// engines and print what each says. For looking into a finding by hand.
//
import { readFileSync } from "fs"
import { buildHarness, Engine } from "./engines"
import { inspect } from "./oracle"

async function main() {
  buildHarness()
  const programs = readFileSync( 0, "utf8" ).split( /^---\n/m ).map( p => p.replace( /\n$/, "" ) )
  const engines = [ new Engine( "ts", 3000, "-probe" ), new Engine( "double", 3000, "-probe" ) ]
  for ( const program of programs ) {
    console.log( `\n=== ${program.slice( 0, 300 ).replace( /\n/g, "\n    " )}` )
    for ( const engine of engines ) {
      const started = Date.now()
      const r = await engine.run( program, 0, engine.name !== "ts" )
      const notes = inspect( engine.name, r ).map( f => `${f.kind.toUpperCase()} ${f.detail}` )
      console.log( `  ${( engine.name === "ts" ? "ts " : "c++" )} ${JSON.stringify( r.out.slice( 0, 260 ) )}${r.out.length > 260 ? `...(${r.out.length})` : ""} ${Date.now() - started > 500 ? `${Date.now() - started}ms` : ""} ${notes.join( " | " ).slice( 0, 400 )}` )
    }
  }
  engines.forEach( e => e.stop() )
}
main()
