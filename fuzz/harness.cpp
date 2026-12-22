// The C++ side of the fuzzer: a server that runs framed programs through a
// fresh machine each. Built with sanitizers by fuzz/engines.ts.
//
//   harness <double|float|fixed> <stderr-log>
//
// Request:  "<bytes> <polls>\n" then that many bytes of program.
// Reply:    "<out-bytes> <log-bytes>\n" then the output, then what the
//           sanitizers logged (recoverable UB) while the program ran.
//
// A crash ends the process; the parent then reads the log file for the reason.
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "ggg.h"

static const unsigned long pollTimes[] = { 0, 100, 1000, 5000 };

// Output past this is cut off, so a program that prints without end shows up as
// a hang (time) rather than as the harness eating all memory.
static const size_t maxOutput = 8u << 20;

template <class T>
struct FuzzRuntime : public ggg::RuntimeT<T> {
  std::string out;
  void write( const ggg::String &s ) override {
    if ( out.size() < maxOutput ) out += s;
  }
};

template <class T>
std::string runProgram( const std::string &program, int polls ) {
  FuzzRuntime<T> machine;
  machine.run( program );
  machine.run( "\n" );
  for ( int i = 0; i < polls && i < 4; i++ ) machine.poll( pollTimes[i] );
  return machine.out;
}

int main( int argc, char **argv ) {
  if ( argc < 3 ) return 2;
  const std::string mode = argv[1];
  if ( !std::freopen( argv[2], "w", stderr ) ) return 2;
  std::setvbuf( stderr, nullptr, _IONBF, 0 );

  int bytes = 0, polls = 0;
  while ( std::scanf( "%d %d", &bytes, &polls ) == 2 ) {
    std::getchar();
    std::string program( (size_t) bytes, '\0' );
    if ( bytes && std::fread( &program[0], 1, (size_t) bytes, stdin ) != (size_t) bytes ) return 2;

    const long logStart = std::ftell( stderr );
    std::string out;
    if ( mode == "float" ) out = runProgram<ggg::FloatTraits>( program, polls );
    else if ( mode == "fixed" ) out = runProgram<ggg::FixedTraits>( program, polls );
    else out = runProgram<ggg::DoubleTraits>( program, polls );

    // The sanitizer runtime writes to fd 2 directly, so read the file back.
    std::string log;
    if ( FILE *f = std::fopen( argv[2], "r" ) ) {
      std::fseek( f, logStart, SEEK_SET );
      char buffer[4096];
      size_t n;
      while ( ( n = std::fread( buffer, 1, sizeof buffer, f ) ) > 0 ) log.append( buffer, n );
      std::fclose( f );
    }
    std::fseek( stderr, 0, SEEK_END );
    std::printf( "%zu %zu\n", out.size(), log.size() );
    std::fwrite( out.data(), 1, out.size(), stdout );
    std::fwrite( log.data(), 1, log.size(), stdout );
    std::fflush( stdout );
  }
  return 0;
}
