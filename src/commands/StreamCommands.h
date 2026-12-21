//
// Created by david on 12/18/26.
//

#ifndef REDIS_CORE_STARTER_CPP_STREAMCOMMANDS_H
#define REDIS_CORE_STARTER_CPP_STREAMCOMMANDS_H

#include "CommandRouter.h"

CommandResult XaddCommand(CommandContext& context, const CommandArgs& args);
CommandResult XrangeCommand(CommandContext& context, const CommandArgs& args);

/**
 * XREAD [BLOCK timeout] STREAMS key1 key2 ... id1 id2 ...
 * Without BLOCK it replies immediately (null array when nothing is new).
 * With BLOCK the client is blocked until an entry arrives or the timeout elapses.
 */
CommandResult XreadCommand(CommandContext& context, const CommandArgs& args);

void register_stream_commands(CommandRouter& router);


#endif //REDIS_CORE_STARTER_CPP_STREAMCOMMANDS_H
