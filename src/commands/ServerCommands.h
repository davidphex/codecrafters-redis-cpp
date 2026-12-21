//
// Created by david on 12/18/26.
//

#ifndef REDIS_CORE_STARTER_CPP_SERVERCOMMANDS_H
#define REDIS_CORE_STARTER_CPP_SERVERCOMMANDS_H

#include "CommandRouter.h"

CommandResult PingCommand(CommandContext& context, const CommandArgs& args);
CommandResult EchoCommand(CommandContext& context, const CommandArgs& args);
CommandResult TypeCommand(CommandContext& context, const CommandArgs& args);
CommandResult InfoCommand(CommandContext& context, const CommandArgs& args);
CommandResult ReplConfCommand(CommandContext& context, const CommandArgs& args);
CommandResult PsyncCommand(CommandContext& context, const CommandArgs& args);
CommandResult WaitCommand(CommandContext& context, const CommandArgs& args);

void register_server_commands(CommandRouter& router);


#endif //REDIS_CORE_STARTER_CPP_SERVERCOMMANDS_H
