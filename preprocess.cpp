#include "instruction.h"


bool parse_and_validate_query(std::string_view query, Command *command){
    if (command == nullptr || query.find('\0') != std::string_view::npos){
        return false;
    }

    query = trim(query);

    if (query.find_first_of("\r\n") != std::string_view::npos){
        return false;
    }

    auto opcode_pos = query.find_first_of(" \t");
    auto it = opcode_mapper.find(query.substr(0, opcode_pos));

    if (it == opcode_mapper.end() || opcode_pos == std::string_view::npos){
        return false;
    }

    query = trim(query.substr(opcode_pos + 1));

    if (query.empty()){
        return false;
    }

    auto key_pos = query.find_first_of(" \t");
    std::string_view key = query.substr(0, key_pos);
    std::string_view value {};

    if (key_pos != std::string_view::npos){
        value = trim(query.substr(key_pos + 1));
    }

    if ((it->second == Opcodes::SET && value.empty()) ||
        (it->second != Opcodes::SET && !value.empty())){
        return false;
    }

    command->opcode = it->second;
    command->key = key;
    command->value = value;

    return true;
}


std::string_view trim(std::string_view str){
    auto first = str.find_first_not_of(" \t\r\n");

    if (first == std::string_view::npos){
        return {};
    }

    auto last = str.find_last_not_of(" \t\r\n");

    return str.substr(first, last - first + 1);
}
