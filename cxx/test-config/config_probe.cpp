#include <string>
#include <type_traits>
#include <utility>
#include "ggg.h"

#ifndef GGG_CONFIG_EXPECT_COMMANDS
#error "GGG_CONFIG_EXPECT_COMMANDS must be defined"
#endif

template <class T, class = void>
struct HasDescription : std::false_type {};
template <class T>
struct HasDescription<T, std::void_t<decltype( std::declval<T>().description )>>
  : std::true_type {};

template <class T, class = void>
struct HasEnumDomains : std::false_type {};
template <class T>
struct HasEnumDomains<T, std::void_t<decltype( std::declval<T>().enumDomains )>>
  : std::true_type {};

template <class T, class = void>
struct HasProcedures : std::false_type {};
template <class T>
struct HasProcedures<T, std::void_t<decltype( std::declval<T>().procedures )>>
  : std::true_type {};

static_assert(
  HasDescription<ggg::CommandTypeT<ggg::FixedTraits>>::value
    == static_cast<bool>( GGGDX_ENABLE ),
  "GGGDX_ENABLE must control command metadata storage"
);
static_assert(
  HasEnumDomains<ggg::MachineT<ggg::FixedTraits>>::value
    == static_cast<bool>( GGGDX_ENABLE ),
  "GGGDX_ENABLE must control the machine enum-domain repository"
);
static_assert(
  HasProcedures<ggg::MachineT<ggg::FixedTraits>>::value
    == static_cast<bool>( GGGTX_ENABLE ),
  "GGGTX_ENABLE must control procedure runtime state"
);

template <class T, class = void>
struct HasStreams : std::false_type {};
template <class T>
struct HasStreams<T, std::void_t<decltype( std::declval<T>().streams )>>
  : std::true_type {};

static_assert(
  HasStreams<ggg::MachineT<ggg::FixedTraits>>::value
    == static_cast<bool>( GGGSX_ENABLE ),
  "GGGSX_ENABLE must control stream runtime state"
);

template <class Traits>
class ProbeRuntime : public ggg::RuntimeT<Traits> {
public:
  std::string output;
  void write( const ggg::String &value ) override {
    output += value;
  }
};

template <class Traits>
int commandCount( ProbeRuntime<Traits> &runtime ) {
  int count = 0;
  while ( runtime.commands->getByIndex( count ) ) count++;
  return count;
}

int main() {
  ProbeRuntime<ggg::FixedTraits> fixed;
  if ( commandCount( fixed ) != GGG_CONFIG_EXPECT_COMMANDS ) return 1;

  #if GGGGX_ENABLE
  ggg::FixedQ16_16 fixedOut;
  const bool fixedSin = ggg::applyOperator(
    "sin", ggg::FixedQ16_16( 0 ), ggg::FixedQ16_16( 0 ), fixedOut
  );
  if ( fixedSin != static_cast<bool>( GGGGX_CORDIC_ENABLE ) ) return 2;

  float floatOut = 0;
  const bool floatSin = ggg::applyOperator( "sin", 0.0f, 0.0f, floatOut );
  if ( floatSin != static_cast<bool>( GGGGX_TRIG_ENABLE ) ) return 3;
  #endif

  #if GGGSX_ENABLE
  // A stream round trip through the configured runtime, fixed-point.
  fixed.run( "S30 L\"s\" S4\nS20 R\"s\" V1,2.5\nS10 R\"s\"\n" );
  if ( fixed.output.find( "S20 R0 V1,2.5\n" ) == std::string::npos ) return 8;
  fixed.output.clear();
  #endif

  #if GGGGX_ENABLE
  // Text( n ) is a storage only with GGGAX_ENABLE; numbers don't notice.
  const std::string noText( "OK F9; unknown storage\n" );
  fixed.run( "G30 L\"t\" T\"Text\" V\"a\"\n" );
  if ( ( fixed.output == "OK\n" ) != static_cast<bool>( GGGAX_ENABLE ) ) return 9;
  if ( !GGGAX_ENABLE && fixed.output != noText ) return 10;
  for ( const char *line : { "G30 L\"n\" S1 T\"Text(4)\"\n", "G30 L\"i\" S1 T1\n" } ) {
    fixed.output.clear();
    fixed.run( line );
    if ( fixed.output != ( GGGAX_ENABLE ? std::string( "OK\n" ) : noText ) ) return 11;
  }
  fixed.output.clear();
  fixed.run( "G30 L\"u\" T\"Uint8\" V7,300\nG10 R\"u\" E\"V\"\n" );
  if ( fixed.output.find( " P0 V7,255\n" ) == std::string::npos ) return 12;
  // The commands that work on text are there with it.
  fixed.output.clear();
  fixed.run( "A48 W\"u\" P1 V\"three\"\nG10 R\"u\" E\"V\"\n" );
  if ( ( fixed.output.find( " P0 V7,5\n" ) != std::string::npos ) != static_cast<bool>( GGGAX_ENABLE ) ) return 16;
  #if GGGSX_ENABLE
  fixed.output.clear();
  fixed.run( "S30 L\"ts\" S2 T\"Text\"\n" );
  if ( fixed.output != ( GGGAX_ENABLE ? std::string( "OK\n" ) : noText ) ) return 13;
  #endif
  fixed.output.clear();
  #endif

  #if GGGTX_ENABLE && GGGPX_ENABLE
  // A quoted text means the same without buffers of text.
  fixed.run( "T9 A\"0\"\nP13 A\"on: \",1\nT0\nT9 A\"\"\nP13 A\"no\"\nT0\n" );
  if ( fixed.output != ";on: 1\nOK\n" ) return 14;
  fixed.output.clear();
  #endif

  #if GGGDX_ENABLE
  fixed.run( "D5\n" );
  const bool advertisesText = fixed.output.find( " V1 L\"Text\" " ) != std::string::npos;
  if ( advertisesText != static_cast<bool>( GGGAX_ENABLE ) ) return 15;
  const bool fixedAdvertisesSin =
    fixed.output.find( "D-51 R13 V45 L\"sin\"" ) != std::string::npos;
  #if GGGGX_ENABLE && GGGGX_TRIG_ENABLE && GGGGX_CORDIC_ENABLE
  if ( !fixedAdvertisesSin ) return 4;
  #else
  if ( fixedAdvertisesSin ) return 5;
  #endif

  ProbeRuntime<ggg::FloatTraits> floating;
  floating.run( "D5\n" );
  const bool floatAdvertisesSin =
    floating.output.find( "D-51 R13 V45 L\"sin\"" ) != std::string::npos;
  #if GGGGX_ENABLE && GGGGX_TRIG_ENABLE
  if ( !floatAdvertisesSin ) return 6;
  #else
  if ( floatAdvertisesSin ) return 7;
  #endif
  #endif

  return 0;
}
