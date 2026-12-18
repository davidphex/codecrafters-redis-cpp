//
// Created by david on 12/18/26.
//

#ifndef REDIS_CORE_STARTER_CPP_TRANSACTIONCOMMANDS_H
#define REDIS_CORE_STARTER_CPP_TRANSACTIONCOMMANDS_H

#include "CommandRouter.h"

std::optional<std::string> MultiCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> ExecCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> DiscardCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> WatchCommand(CommandContext& context, const CommandArgs& args);
std::optional<std::string> UnwatchCommand(CommandContext& context, const CommandArgs& args);

void register_transaction_commands(CommandRouter& router);


#endif //REDIS_CORE_STARTER_CPP_TRANSACTIONCOMMANDS_H
