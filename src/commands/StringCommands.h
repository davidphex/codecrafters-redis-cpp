//
// Created by david on 12/12/26.
//

#ifndef REDIS_CORE_STARTER_CPP_STRINGCOMMANDS_H
#define REDIS_CORE_STARTER_CPP_STRINGCOMMANDS_H

#include "CommandRouter.h"

std::optional<std::string> SetCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> GetCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> IncrCommand(CommandContext& context, const CommandArgs& args);

void register_string_commands(CommandRouter& router);


#endif //REDIS_CORE_STARTER_CPP_STRINGCOMMANDS_H
