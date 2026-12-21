//
// Created by david on 12/12/26.
//

#ifndef REDIS_CORE_STARTER_CPP_STRINGCOMMANDS_H
#define REDIS_CORE_STARTER_CPP_STRINGCOMMANDS_H

#include "CommandRouter.h"

CommandResult SetCommand(CommandContext& context, const CommandArgs& args);
CommandResult GetCommand(CommandContext& context, const CommandArgs& args);
CommandResult IncrCommand(CommandContext& context, const CommandArgs& args);

void register_string_commands(CommandRouter& router);


#endif //REDIS_CORE_STARTER_CPP_STRINGCOMMANDS_H
