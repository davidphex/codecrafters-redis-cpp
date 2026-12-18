//
// Created by david on 12/18/26.
//

#ifndef REDIS_CORE_STARTER_CPP_LISTCOMMANDS_H
#define REDIS_CORE_STARTER_CPP_LISTCOMMANDS_H

#include "CommandRouter.h"

std::optional<std::string> RpushCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> LpushCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> LrangeCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> LlenCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> LpopCommand(CommandContext& context, const CommandArgs& args);

/**
 * BLPOP key timeout
 * The timeout is a float in seconds; 0 blocks forever.
 * If the list has an element, replies immediately with [key, element].
 * Otherwise the client is blocked until a push delivers an element,
 * or the timeout elapses and a null array is sent.
 */
std::optional<std::string> BlpopCommand(CommandContext& context, const CommandArgs& args);

void register_list_commands(CommandRouter& router);


#endif //REDIS_CORE_STARTER_CPP_LISTCOMMANDS_H
