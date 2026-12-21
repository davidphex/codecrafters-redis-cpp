//
// Created by david on 12/18/26.
//

#ifndef REDIS_CORE_STARTER_CPP_TRANSACTIONCOMMANDS_H
#define REDIS_CORE_STARTER_CPP_TRANSACTIONCOMMANDS_H

#include "CommandRouter.h"

CommandResult MultiCommand(CommandContext& context, const CommandArgs& args);
CommandResult ExecCommand(CommandContext& context, const CommandArgs& args);
CommandResult DiscardCommand(CommandContext& context, const CommandArgs& args);
CommandResult WatchCommand(CommandContext& context, const CommandArgs& args);
CommandResult UnwatchCommand(CommandContext& context, const CommandArgs& args);

void register_transaction_commands(CommandRouter& router);


#endif //REDIS_CORE_STARTER_CPP_TRANSACTIONCOMMANDS_H
