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
#include <sanitizer/allocator_interface.h>
#include "ggg.h"

static const unsigned long pollTimes[] = { 0, 100, 1000, 5000 };

// What the host pushes into the stream bound to "in" before each poll.
static const char *pushes[] = { "1,2.5 3\n", "K 4", "0G0a80 ,", "\xE2\x88\x85 1. -7e-1\n" };

template <class T>
void offerStreams( ggg::MachineT<T> &machine ) {
  ggg::offerStream( &machine, "in", false );
  ggg::offerStream( &machine, "out", true );
}

template <class T>
void pollAll( ggg::MachineT<T> &machine, int polls ) {
  for ( int i = 0; i < polls && i < 4; i++ ) {
    ggg::streamPushText<T>( &machine, "in", pushes[i] );
    machine.poll( pollTimes[i] );
  }
}

// What the host reads from the stream bound to "out", as a P10 line.
template <class T>
std::string pulled( ggg::MachineT<T> &machine ) {
  auto *stream = ggg::boundStream<T>( &machine, "out" );
  const bool text = stream && !stream->holdsText() && !ggg::streamEncodingLetter( stream );
  std::vector<uint8_t> bytes;
  ggg::streamPull<T>( &machine, "out", bytes );
  if ( bytes.empty() ) return "";
  std::string line = "\nP10 V";
  if ( text ) for ( size_t i = 0; i + 1 < bytes.size(); i++ ) line += bytes[i] == '\n' ? ',' : (char) bytes[i];
  else for ( size_t i = 0; i < bytes.size(); i++ ) line += ( i ? "," : "" ) + std::to_string( (int) bytes[i] );
  return line + "\n";
}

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

// Bytes really allocated, now and at most, for holding a machine to its budget.
static size_t liveBytes = 0, peakBytes = 0;
static void onMalloc( const volatile void *p, size_t ) {
  liveBytes += __sanitizer_get_allocated_size( p );
  if ( liveBytes > peakBytes ) peakBytes = liveBytes;
}
static void onFree( const volatile void *p ) {
  // Null, and memory from before the hooks, count for nothing.
  if ( !p || !__sanitizer_get_ownership( p ) ) return;
  const size_t bytes = __sanitizer_get_allocated_size( p );
  liveBytes = bytes < liveBytes ? liveBytes - bytes : 0;
}

// Prints the machine's whole state as far as a program can see it.
static const char *probe =
  "P10 V1\nG1\nT13\nT0\nT1\nT20 L\"x\"\nG30 L\"probe\" S3 V1,2,3\nP10 V$probe\nG25 R\"probe\"\n"
  "T10 L\"probe\"\nP10 V7\nT0\nT11 R\"probe\"\nT13\nT9 V1,2 R\"it\"\nP10 V$it\nT0\nG1\n"
  "S1\nS30 L\"probe\" S4 M\"in\"\nS20 R\"probe\" V1,2\nS10 R0\nS25 R0 W\"probe\"\nS8 R0 W\"probe\"\nG10 R\"probe\"\n";

// The promises about limits: whatever a program does, it stays inside its
// memory, and a reset gives back a machine that can't be told from a new one.
template <class T>
void checkLimits( const std::string &program, int polls ) {
  struct Quiet : public ggg::RuntimeT<T> {
    std::string out;
    size_t written = 0, resetAt = 0;
    int asksLeft = 0;              // reset when shouldStop() has been asked this often
    bool shouldStop() override {
      if ( asksLeft && !--asksLeft ) this->reset();
      return false;
    }
    void write( const ggg::String &s ) override {
      written += s.size();
      if ( resetAt && written >= resetAt ) { resetAt = 0; this->reset(); }
      if ( out.size() + s.size() <= out.capacity() ) out += s;
    }
  };
  typename T::Number cells[4] = { 1, 2, 3, 4 };
  Quiet machine, fresh;
  machine.out.reserve( 1 << 16 );
  fresh.out.reserve( 1 << 16 );
  auto addHost = [&]( Quiet &m, typename T::Number *data ) {
    auto *host = new ggg::Matrix<typename T::Number, false, T>( { 4 }, data );
    host->name = "host";
    m.addRegister( host );
  };
  typename T::Number other[4] = { 1, 2, 3, 4 };
  addHost( machine, cells );
  addHost( fresh, other );
  offerStreams<T>( machine );
  offerStreams<T>( fresh );
  machine.limits.maxMemory = 64 << 10;
  machine.limits.maxMatrixMemory = 32 << 10;
  machine.limits.maxProcedureMemory = 16 << 10;
  machine.limits.maxStreamMemory = 8 << 10;
  machine.limits.maxWork = 50000;

  // Once to the end, once with a reset from inside the output, and once with
  // one from the middle of a command.
  for ( int pass = 0; pass < 3; pass++ ) {
    machine.asksLeft = pass == 2 ? 1 + (int) ( program.size() % 7 ) : 0;
    machine.resetAt = pass == 1 ? machine.written + 1 + program.size() % 40 : 0;
    const size_t before = liveBytes;
    peakBytes = liveBytes;
    machine.run( program );     // left without its last End
    pollAll<T>( machine, polls );
    // Room for buffers being doubled and for what each is rounded up to.
    // run() takes a copy of the text, which is the host's.
    if ( peakBytes > before + program.size() + 2 * (size_t) machine.limits.maxMemory )
      std::fprintf( stderr, "limits: held %zu bytes of a %d byte budget\n", peakBytes - before, machine.limits.maxMemory );
    if ( machine.memory.used() > (size_t) machine.limits.maxMemory )
      std::fprintf( stderr, "limits: counted past the budget\n" );
    machine.resetAt = 0;
    machine.asksLeft = 0;
    machine.reset();
    if ( machine.memory.used() )
      std::fprintf( stderr, "reset: %zu bytes still counted\n", machine.memory.used() );
    if ( liveBytes > before + 4096 )
      std::fprintf( stderr, "reset: %zu bytes still held\n", liveBytes - before );
    machine.out.clear();
    fresh.out.clear();
    machine.run( probe );
    fresh.run( probe );
    if ( machine.out != fresh.out )
      std::fprintf( stderr, "reset: not like a new machine:\n%s\n-- new:\n%s\n--\n", machine.out.c_str(), fresh.out.c_str() );
    machine.reset();
    fresh.reset();
  }
}

template <class T>
std::string runProgram( const std::string &program, int polls ) {
  FuzzRuntime<T> machine;
  offerStreams<T>( machine );
  machine.run( program );
  machine.run( "\n" );
  pollAll<T>( machine, polls );
  return machine.out + pulled<T>( machine );
}

int main( int argc, char **argv ) {
  if ( argc < 3 ) return 2;
  const std::string mode = argv[1];
  if ( !std::freopen( argv[2], "w", stderr ) ) return 2;
  std::setvbuf( stderr, nullptr, _IONBF, 0 );
  __sanitizer_install_malloc_and_free_hooks( onMalloc, onFree );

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

    if ( mode == "float" ) checkLimits<ggg::FloatTraits>( program, polls );
    else if ( mode == "fixed" ) checkLimits<ggg::FixedTraits>( program, polls );
    else checkLimits<ggg::DoubleTraits>( program, polls );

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
