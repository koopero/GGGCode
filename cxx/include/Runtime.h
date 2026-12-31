#pragma once
#include "./Config.h"
#include "./Machine.h"

#if GGGPX_ENABLE
#include "./Print.h"
#endif
#if GGGGX_ENABLE
#include "./MatrixCommands.h"
#include "./Blit.h"
#include "./Convolve.h"
#include "./Map.h"
#endif
#if GGGAX_ENABLE
#include "./TextCommands.h"
#endif
#if GGGTX_ENABLE
#include "./FlowCommands.h"
#endif
#if GGGSX_ENABLE
#include "./StreamCommands.h"
#endif
#if GGGDX_ENABLE
#include "./DocCommands.h"
#endif

namespace ggg {

  // Register the command surface selected by Config.h. Applications with a
  // custom machine may call this from setup(); RuntimeT does it automatically.
  template <class T>
  inline void addConfiguredCommands( MachineT<T> *machine ) {
    #if GGGPX_ENABLE
    machine->addCommand( new PrintNumbersT<T>() );
    machine->addCommand( new PrintStringT<T>() );
    #endif

    #if GGGGX_ENABLE
    machine->addCommand( new MatrixReadT<T>() );
    machine->addCommand( new MatrixWriteT<T>() );
    machine->addCommand( new MatrixBlitT<T>() );
    machine->addCommand( new MatrixConvolveT<T>() );
    machine->addCommand( new MatrixMapT<T>() );
    machine->addCommand( new MatrixWatchT<T>() );
    machine->addCommand( new MatrixInitT<T>() );
    machine->addCommand( new MatrixListT<T>() );
    #endif

    #if GGGTX_ENABLE
    machine->addCommand( new BlockEndT<T>() );
    machine->addCommand( new OtherwiseT<T>() );
    machine->addCommand( new ConditionalT<T>() );
    machine->addCommand( new ProcedureInitT<T>() );
    machine->addCommand( new ProcedureRunT<T>() );
    machine->addCommand( new AsyncExportT<T>() );
    machine->addCommand( new ProcedureReadT<T>() );
    machine->addCommand( new LabelT<T>() );
    machine->addCommand( new JumpT<T>() );
    #endif

    #if GGGSX_ENABLE
    machine->addCommand( new StreamListT<T>() );
    machine->addCommand( new StreamReadT<T>() );
    machine->addCommand( new StreamDrainT<T>() );
    machine->addCommand( new StreamPushT<T>() );
    machine->addCommand( new StreamPeekT<T>() );
    machine->addCommand( new StreamDescribeT<T>() );
    machine->addCommand( new StreamOpenT<T>() );
    #endif

    #if GGGAX_ENABLE
    machine->addCommand( new TextJoinT<T>() );
    machine->addCommand( new TextSplitT<T>() );
    machine->addCommand( new TextFitT<T>() );
    machine->addCommand( new TextIsT<T>() );
    machine->addCommand( new TextWhichT<T>() );
    machine->addCommand( new TextNumberT<T>() );
    machine->addCommand( new TextLengthT<T>() );
    #endif

    #if GGGDX_ENABLE
    machine->addCommand( new LanguageDescriptionT<T>() );
    machine->addCommand( new LanguageBasicsT<T>() );
    machine->addCommand( new CommandsListT<T>() );
    machine->addCommand( new EnumsListT<T>() );
    machine->addCommand( new ControlsListT<T>() );
    #endif
  }

  template <class T = DefaultTraits>
  class RuntimeT : public MachineT<T> {
  public:
    RuntimeT() {
      addConfiguredCommands<T>( this );
    }
  };

  using Runtime = RuntimeT<>;
}
