//
// Created by david on 12/18/26.
//

#ifndef REDIS_CORE_STARTER_CPP_SERVERCOMMANDS_H
#define REDIS_CORE_STARTER_CPP_SERVERCOMMANDS_H

#include "CommandRouter.h"

std::optional<std::string> PingCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> EchoCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> TypeCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> InfoCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> ReplConfCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> PsyncCommand(CommandContext& context, const CommandArgs& args);

void register_server_commands(CommandRouter& router);


#endif //REDIS_CORE_STARTER_CPP_SERVERCOMMANDS_H
