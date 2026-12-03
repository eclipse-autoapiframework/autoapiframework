/********************************************************************************
 * Copyright (c) 2026 ZF Friedrichshafen AG
 * 
 * See the NOTICE file(s) distributed with this work for additional
 * information regarding copyright ownership.
 *
 * This program and the accompanying materials are made available under the
 * terms of the Apache License Version 2.0 which is available at
 * https://www.apache.org/licenses/LICENSE-2.0
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Contributors:
 *   Thomas Pfleiderer - initial function designer
 *   Thomas Pfleiderer - support 4.1, Support YAML comments, Drag & Drop, Enums in afs files added
 ********************************************************************************/
 
#include "validate_function.h"

#include "meta_model.h"
#include "function_specification.h"

#include <cstdint>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <regex>
#include <set>

#include "yaml_parser.h"

namespace afd 
{
    bool ValidateFunction::PythonCheckIsOK(const std::string& content, const PythonRunner& runner, std::string& error)
    {
        if (!runner)
        {
            error = "Python validation is not available.";
            return false;
        }

        // The Python validation reads a file. The content is written to a temporary file,
        // so the same text is checked as by SyntaxCheckIsOK, including unsaved changes.
        std::error_code ec;
        const std::filesystem::path tempDir = std::filesystem::temp_directory_path(ec);
        if (ec)
        {
            error = "Python validation: no temporary directory available (" + ec.message() + ").";
            return false;
        }
        std::mt19937_64 random(static_cast<std::uint64_t>(
            std::chrono::steady_clock::now().time_since_epoch().count()) ^ std::random_device{}());
        const std::filesystem::path tempFile =
            tempDir / ("afd_validation_" + std::to_string(random()) + ".afs");
        {
            std::ofstream file(tempFile, std::ios::binary | std::ios::trunc);
            file << content;
            if (!file)
            {
                error = "Python validation: cannot write the temporary file " + tempFile.u8string() + ".";
                std::filesystem::remove(tempFile, ec);
                return false;
            }
        }

        std::vector<std::string> output;
        const int exitCode = runner(tempFile.u8string(), output);
        std::filesystem::remove(tempFile, ec);

        if (exitCode == 0)
        {
            return true;
        }
        error = ExtractPythonErrors(output);
        if (error.empty())
        {
            error = "Python validation failed (exit code " + std::to_string(exitCode) + ").";
        }
        return false;
    }

    std::string ValidateFunction::ExtractPythonErrors(const std::vector<std::string>& output) const
    {
        // Keep the error lines and the description line that follows a [FAIL] line.
        std::string result;
        bool nextLineIsDescription = false;
        for (const std::string& line : output)
        {
            const std::size_t first = line.find_first_not_of(" \t\r\n");
            const std::size_t last = line.find_last_not_of(" \t\r\n");
            const std::string trimmed = first == std::string::npos ? "" : line.substr(first, last - first + 1);

            if (trimmed.find("[FAIL]") != std::string::npos ||
                trimmed.find("[SCHEMA ERRORS]") != std::string::npos ||
                trimmed.find("[SEMANTIC ERRORS]") != std::string::npos ||
                trimmed.find("[YAML ERROR]") != std::string::npos ||
                trimmed.find("[FILE ERROR]") != std::string::npos ||
                trimmed.find("[UNEXPECTED ERROR]") != std::string::npos ||
                trimmed.rfind("ERROR:", 0) == 0)
            {
                result += trimmed + "\n";
                nextLineIsDescription = true;
            }
            else if (nextLineIsDescription && !trimmed.empty() && trimmed[0] != '-')
            {
                result += "    " + trimmed + "\n";
                nextLineIsDescription = false;
            }
            else
            {
                nextLineIsDescription = false;
            }
        }
        return result;
    }

    bool ValidateFunction::SyntaxCheckIsOK(const MetaModel& metaModel, const std::string& content, std::string& error)
    {
        YamlParser parser;
        const YamlNodePtr root = parser.ParseText(content, error);
        if (!root)
        {
            return false;
        }
        const YamlNodePtr functionSpecification = root->Find(FunctionSpecification::kRootKey);
        if (!functionSpecification || !functionSpecification->IsMap())
        {
            error = std::string("'") + std::string(FunctionSpecification::kRootKey) + "' root key not found.";
            return false;
        }

        if (!HeaderSyntaxCheck(functionSpecification, error))
        {
            return false;
        }

        if (!ValidateEnumDefinitions(functionSpecification, metaModel, error))
        {
            return false;
        }

        if (!InterfaceTypesSyntaxCheck(functionSpecification, metaModel, error))
        {
            return false;
        }

        return true;
    }

    bool ValidateFunction::HeaderSyntaxCheck(const YamlNodePtr& root, std::string& error)
    {
        const auto name = root->ScalarOf(FunctionSpecification::kNameKey);
        const auto version = root->ScalarOf(FunctionSpecification::kVersionKey);
     
        if (name.size() == 0 || version.size() == 0)
        {
            error = std::string(FunctionSpecification::kNameKey) + " or " + std::string(FunctionSpecification::kVersionKey) 
                    + std::string(" in the function specification not found.");  
            return false;
        }
        if (name.find('-') != std::string::npos)
        {
            error = "Function specification name '" + name + "' must not contain '-'.";
            return false;
        }
        return true;
    }

    bool ValidateFunction::ValidateEnumDefinitions(const YamlNodePtr& root, const MetaModel& metaModel, std::string& error)
    {
        const YamlNodePtr enums = root->Find(FunctionSpecification::kEnumsKey);
        if (!enums)
        {
            return true;
        }
        if (!enums->IsMap())
        {
            error = std::string(FunctionSpecification::kEnumsKey) + " must be a mapping.";
            return false;
        }
        for (const auto& entry : enums->GetMap())
        {
            YamlNodePtr valueList = entry.second;
            if (valueList && valueList->IsMap())
            {
                for (const auto& attribute : valueList->GetMap())
                {
                    if (attribute.first != kDescriptionKey && attribute.first != FunctionSpecification::kEnumValuesKey)
                    {
                        error = "Enum '" + entry.first + "': invalid property '" + attribute.first + "'.";
                        return false;
                    }
                }
                valueList = valueList->Find(FunctionSpecification::kEnumValuesKey);
            }
            if (!valueList || !valueList->IsSequence())
            {
                error = "Enum '" + entry.first + "' must be a list of values or a mapping with '" + FunctionSpecification::kEnumValuesKey + "'.";
                return false;
            }

            std::vector<std::string> values;
            for (const YamlNodePtr& value : valueList->GetSequence())
            {
                if (!value || !value->IsScalar() || value->GetScalar().empty())
                {
                    error = "Enum '" + entry.first + "': values must be non-empty scalars.";
                    return false;
                }
                if (std::find(values.begin(), values.end(), value->GetScalar()) != values.end())
                {
                    error = "Enum '" + entry.first + "': duplicate value '" + value->GetScalar() + "'.";
                    return false;
                }
                values.push_back(value->GetScalar());
            }

            // An enum that also exists in the meta model must be identical to it.
            if (const std::vector<std::string>* const expected = metaModel.FindEnumValues(entry.first))
            {
                if (*expected != values)
                {
                    error = "Enum '" + entry.first + "' differs from the meta model definition.\n\nValid would be:\n";
                    for (const std::string& value : *expected)
                    {
                        error += "  - " + value + "\n";
                    }
                    return false;
                }
            }
        }
        return true;
    }

    bool ValidateFunction::InterfaceTypesSyntaxCheck(const YamlNodePtr& root, const MetaModel& metaModel, std::string& error)
    {
        const YamlNodePtr dataInterfaces = root->Find(FunctionSpecification::kDataInterfacesKey);
        const YamlNodePtr parameters = root->Find(FunctionSpecification::kParametersKey);
        const YamlNodePtr scheduling = root->Find(FunctionSpecification::kSchedulingKey);   
        const YamlNodePtr errors = root->Find(FunctionSpecification::kErrorsKey);
        if (!dataInterfaces || !parameters || !scheduling)
        {
            error = std::string(FunctionSpecification::kDataInterfacesKey) + " or " + std::string(FunctionSpecification::kParametersKey) 
                + " or " + std::string(FunctionSpecification::kSchedulingKey) + " not found.";
            return false;
        }

        // Signals
        if (!SyntaxCheckForSequence(dataInterfaces, FunctionSpecification::kNamePathKey, error, FunctionSpecification::kDataInterfacesKey)) 
        {
            return false;
        }
        if (!ValidateProperties(root, dataInterfaces, afd::kDataInterfaceTypeKey, metaModel, error))
        {
            return false;
        }       

        // Parameters
        if (!SyntaxCheckForSequence(parameters, FunctionSpecification::kNamePathKey, error, FunctionSpecification::kParametersKey)) 
        {
            return false;
        }
        if (!ValidateParameterNames(parameters, error))
        {
            return false;
        }
        if (!ValidateProperties(root, parameters, afd::kParameterInterfaceTypeKey, metaModel, error))
        {
            return false;
        }                          

        // Scheduling
        if (!SyntaxCheckForSequence(scheduling, FunctionSpecification::kFunctionNameKey, error, FunctionSpecification::kSchedulingKey)) 
        {
            return false;
        }
        for (const YamlNodePtr& item : scheduling->GetSequence())
        {
            const std::string& name = item->Find(FunctionSpecification::kFunctionNameKey)->GetScalar();
            const std::string::size_type dot = name.find('.');
            if (dot == std::string::npos || dot == 0 || dot == name.size() - 1 ||
                name.find('.', dot + 1) != std::string::npos)
            {
                error = "Scheduling functionName '" + name
                    + "' must have two non-empty parts separated by a single '.'.";
                return false;
            }
        }
        if (!ValidateProperties(root, scheduling, afd::kSchedulingInterfaceTypeKey, metaModel, error))
        {
            return false;
        } 

        if (!ValidateSupervision(scheduling, error))        
        {
            return false;
        }                
        if (!ValidateFunctionExecutionOrder(scheduling, error))
        {
            return false;
        }

        // Errors
        if (errors)
        {
            if (!SyntaxCheckForSequence(errors, FunctionSpecification::kNamePathKey, error, FunctionSpecification::kErrorsKey))
            {
                return false;
            }
            
            if (!ValidateProperties(root, errors, afd::kErrorInterfaceTypeKey, metaModel, error))
            {
                return false;
            }
        }

        return true;
    }

    bool ValidateFunction::ValidateProperties(const YamlNodePtr& functionSpecification, const YamlNodePtr& dataInterfaces, 
                            const std::string& interfaceTypeName, const MetaModel& metaModel, std::string& error)
    {
        if (!ValidatePropertyExists(dataInterfaces, interfaceTypeName, metaModel, error))
        {
            return false;
        }
        if (!ValidateBoolean(dataInterfaces, interfaceTypeName, metaModel, error))
        {
            return false;
        }           
        if (!ValidateEnums(dataInterfaces, interfaceTypeName, metaModel, error))
        {
            return false;
        }
        if (!ValidateMandatory(dataInterfaces, interfaceTypeName, metaModel, error))
        {
            return false;
        }  
        if (!ValidateType(functionSpecification, dataInterfaces, metaModel, error))
        {
            return false;
        }
        return true;
    }

    bool ValidateFunction::ValidateSupervision(const YamlNodePtr& dataInterfaces, std::string& error)
    {
        for (const YamlNodePtr& item : dataInterfaces->GetSequence())
        {
            if (!item || !item->IsMap())
            {
                error = "Each collection item must be a mapping.";
                return false;
            }

            // in scheduling it is functionName
            const std::string itemFunctionName = item->Find(kFunctionNameKey) ? item->Find(kFunctionNameKey)->GetScalar() : "<unknown>";               
            const auto itemSupervision = item->Find(kSupervisionKey);  
            if (itemSupervision)
            {
                const std::string required = itemSupervision->Find(kSupervisionRequiredKey) ? itemSupervision->Find(kSupervisionRequiredKey)->GetScalar() : "<unknown>";
                if (required == kFalseKey)
                {
                    continue;
                }
                else if (required == kTrueKey)
                {
                    const auto type = itemSupervision->Find(kSupervisionTypeKey);                    
                    const auto alive = itemSupervision->Find(kSupervisionAliveKey);
                    const auto deadline = itemSupervision->Find(kSupervisionDeadlineKey);
                    const auto logical = itemSupervision->Find(kSupervisionLogicalKey);
                    if(!type || (!alive && !deadline && !logical))
                    {
                        error = "Missing supervision fields for item '" + itemFunctionName + "'";
                        return false;
                    }
                    for (const YamlNodePtr& typeItem : type->GetSequence())
                    {
                        if (!typeItem || !typeItem->IsScalar() || typeItem->GetScalar().empty())
                        {
                            error = "Each supervision type must be a non-empty scalar for item '" + itemFunctionName + "'";
                            return false;
                        }

                        const auto requiredType = itemSupervision->Find(typeItem->GetScalar());     
                        if (!requiredType)
                        {
                            error = "Missing required supervision type " + typeItem->GetScalar() + " for item '" + itemFunctionName + "'";
                            return false;
                        }
                    }
                    if (alive)
                    {
                        const auto minIndications = alive->Find(kMinIndicationsKey);
                        const auto maxIndications = alive->Find(kMaxIndicationsKey);
                        const auto referenceCycleMs = alive->Find(kReferenceCycleMsKey);
                        if (!minIndications && !maxIndications && !referenceCycleMs)
                        {
                            error = "Supervision of type '" + std::string(kSupervisionAliveKey) + "' has no content for item '" + itemFunctionName + "'";
                            return false;
                        }
                    }
                    if (deadline)
                    {
                        const auto maxExecutionTimeMs = deadline->Find(kMaxExecutionTimeMsKey);
                        if (!maxExecutionTimeMs)
                        {
                            error = "Supervision of type '" + std::string(kSupervisionDeadlineKey) + "' has no content for item '" + itemFunctionName + "'";
                            return false;
                        }
                    }
                    if (logical)
                    {
                        const auto predecessorRefs = logical->Find(kPredecessorRefsKey);
                        const auto successorRefs = logical->Find(kSuccessorRefsKey);
                        if (!predecessorRefs && !successorRefs)
                        {
                            error = "Supervision of type '" + std::string(kSupervisionLogicalKey) + "' has no content for item '" + itemFunctionName + "'";
                            return false;
                        }
                    }
                    continue;
                }                
                else
                {
                    error = "Invalid supervision node: '" + itemFunctionName + "'\n expect node '" + std::string(kSupervisionRequiredKey)
                            + " = " + std::string(kTrueKey) + " or " + std::string(kFalseKey)+ "'";
                    return false;
                }             
            }
        }
        return true;
    }    

    bool ValidateFunction::ValidateFunctionExecutionOrder(const YamlNodePtr& scheduling, std::string& error)
    {
        std::map<std::string, std::string> predecessors;
        for (const YamlNodePtr& item : scheduling->GetSequence())
        {
            const std::string& name = item->Find(kFunctionNameKey)->GetScalar();
            const YamlNodePtr previous = item->Find("previousRunnableRef");
            if (previous && !previous->IsScalar())
            {
                error = "previousRunnableRef for '" + name + "' must be a scalar.";
                return false;
            }
            if (!predecessors.emplace(name, previous ? previous->GetScalar() : "").second)
            {
                error = "Duplicate scheduling functionName '" + name + "'.";
                return false;
            }
        }

        for ( auto& entry : predecessors)
        {
            if (!entry.second.empty() && predecessors.find(entry.second) == predecessors.end())
            {
                entry.second.clear();  // or: entry.second = "";;
            }
        }

        std::set<std::string> completed;
        for (const auto& entry : predecessors)
        {
            std::set<std::string> path;
            std::string current = entry.first;
            while (!current.empty() && completed.find(current) == completed.end())
            {
                if (!path.insert(current).second)
                {
                    error = "Cycle in scheduling previousRunnableRef involving '" + current + "'.";
                    return false;
                }
                current = predecessors.at(current);
            }
            completed.insert(path.begin(), path.end());
        }
        return true;
    }
    
    bool ValidateFunction::SyntaxCheckForSequence(const YamlNodePtr& node, const std::string& key, std::string& error, const std::string& displayName)
    {
        for (const YamlNodePtr& dataInterface : node->GetSequence())
        {
            const YamlNodePtr namePath = dataInterface
                ? dataInterface->Find(key)
                : nullptr;
            if (!dataInterface || !dataInterface->IsMap() || !namePath || !namePath->IsScalar() || namePath->GetScalar().empty())
            {
                error = "Each " + displayName + " must be a mapping with a non-empty " + key + ".";
                return false;
            }
        }        
        return true;
    }

    bool ValidateFunction::ValidateParameterNames(const YamlNodePtr& parameters, std::string& error)
    {
        static const std::regex parameterNamePattern(R"(^Vehicle(?:\.[A-Za-z0-9_]+){2,}$)");
        for (const YamlNodePtr& parameter : parameters->GetSequence())
        {
            const std::string name = parameter->Find(FunctionSpecification::kNamePathKey)->GetScalar();
            if (!std::regex_match(name, parameterNamePattern))
            {
                error = "Parameter name '" + name + "' must follow the hierarchical naming convention "
                    "Vehicle.<Domain/Subdomains>.<Parameter>.";
                return false;
            }
        }
        return true;
    }

    bool ValidateFunction::ValidatePropertyExists(const YamlNodePtr& dataInterfaces, const std::string& interfaceTypeName,
                                            const MetaModel& metaModel, std::string& error)
    {
        std::vector<std::string> validPropertyNamesFromMetaModel = metaModel.ColumnsFor(interfaceTypeName, {});
        const YamlNodePtr* const type = metaModel.FindInterfaceType(interfaceTypeName);
        const YamlNodePtr companionDefinitions = type && interfaceTypeName == kDataInterfaceTypeKey
            ? (*type)->Find(kRuntimeCompanionKey) : nullptr;
        validPropertyNamesFromMetaModel.push_back(kEnumRefKey); // exception: enumRef is allowed too

        bool syntaxError = false;
        std::string text = "";
        for (const YamlNodePtr& item : dataInterfaces->GetSequence())
        {
            if (!item || !item->IsMap())
            {
                error = "Each collection item must be a mapping.";
                return false;
            }
            for (const auto& property : item->GetMap())
            {
                if (property.first == kRuntimeCompanionKey && companionDefinitions && companionDefinitions->IsMap())
                {
                    if (!property.second || !property.second->IsMap())
                    {
                        error = std::string(kRuntimeCompanionKey) + " must be a mapping.";
                        return false;
                    }
                    for (const auto& companion : property.second->GetMap())
                    {
                        if (!companionDefinitions->Find(companion.first))
                        {
                            error = "Invalid " + std::string(kRuntimeCompanionKey) + ": " + companion.first;
                            return false;
                        }
                    }
                    continue;
                }
                const auto it = std::find(validPropertyNamesFromMetaModel.begin(),
                                    validPropertyNamesFromMetaModel.end(), property.first);
                if (it == validPropertyNamesFromMetaModel.end())
                {
                    syntaxError = true;
                    text += " " + property.first;
                }
            }
        }

        if (syntaxError)
        {
            error = "Invalid properties found: " + text;
            return false;
        }
        return true;
    }

    bool ValidateFunction::SkipASILProperty(const YamlNodePtr& item, const std::string& interfaceTypeName)
    {
        if (interfaceTypeName == kDataInterfaceTypeKey)
        {
            const std::string itemFusa = item->Find(kFuSaKey) ? item->Find(kFuSaKey)->GetScalar() : "";  
            if (itemFusa == kFalseKey)
            {
                return true;
            }
        }

        return false;
    }

    bool ValidateFunction::ValidateEnums(const YamlNodePtr& dataInterfaces, const std::string& interfaceTypeName,
                                         const MetaModel& metaModel, std::string& error)
    {
        std::map<std::string, std::string> propertiesWithEnumRef;
        if (const YamlNodePtr* const type = metaModel.FindInterfaceType(interfaceTypeName))
        {
            const YamlNodePtr properties = (*type)->Find(kPropertiesKey);
            if (properties && properties->IsMap())
            {
                for (const auto& property : properties->GetMap())                
                {
                    const YamlNodePtr enumRef = property.second->Find(kEnumRefKey);
                    if (enumRef && enumRef->IsScalar())
                    {
                        propertiesWithEnumRef.insert(std::make_pair(property.first, enumRef->GetScalar()));
                    }
                }
            }
        }

        for (const YamlNodePtr& item : dataInterfaces->GetSequence())
        {
            if (!item || !item->IsMap())
            {
                error = "Each collection item must be a mapping.";
                return false;
            }

            const bool skipASILCheck = SkipASILProperty(item, interfaceTypeName);
            // in scheduling it is functionName
            const std::string itemFunctionName = item->Find(kFunctionNameKey) ? item->Find(kFunctionNameKey)->GetScalar() : "<unknown>";               
            const std::string itemName = item->Find(kNameKey) ? item->Find(kNameKey)->GetScalar() : itemFunctionName;                   
          
            for (const auto& property : item->GetMap())
            {
                if (SkipCertainPropertiesFromSyntaxCheck(property.first, true, false))
                {
                    continue;
                }
                if (skipASILCheck && (property.first == kASILKey))
                {
                    if (property.second->GetScalar() != "")
                    {
                        error =  itemName +":\n" + kFuSaKey + " is set to false, " + kASILKey +" should be empty, instead it is " + property.second->GetScalar() + ".";
                        return false;                        
                    }

                    continue;
                }                

                const auto it = propertiesWithEnumRef.find(property.first.c_str());
                if (it != propertiesWithEnumRef.end())
                {
                    if (!metaModel.ValidateEnumValue(property.first, it->second, property.second->GetScalar(), error))
                    {
                        error +=  "\n(" + itemName + ")";
                        return false;
                    }  
                }
            }
        }        
        return true;
    }

    bool ValidateFunction::ValidateDefaultValueEnum(const std::string& itemName, const YamlNodePtr& functionSpecification, 
                            const std::string& defaultValue, const std::string& enumName, const MetaModel& metaModel, std::string& error)
    {    
        const auto enums = GetEnums(functionSpecification);
        for (const auto& enumPair : enums)
        {
            if (enumPair.first == enumName)
            {
                for (const auto& enumValue : enumPair.second)
                {
                    if (enumValue == defaultValue)
                    {
                        return true;
                    }
                }
                error = "Default value syntax check: failed\n\nInvalid enum value '" + defaultValue +"' for property '" + enumName + "'. (" + itemName + ")";
                error += "\n\nValid would be:\n";
                for (const auto& value : enumPair.second)
                {
                    error += "  - " + value + "\n";
                }
                return false;
            }
        }

        if (!metaModel.ValidateEnumValue( "", enumName, defaultValue, error))
        {
            return false;
        }
        return true;
    }

    bool ValidateFunction::ValidateBoolean(const YamlNodePtr& dataInterfaces, const std::string& interfaceTypeName,
                                         const MetaModel& metaModel, std::string& error)
    {
        std::map<std::string, std::string> propertiesWithBooleanType;
        if (const YamlNodePtr* const type = metaModel.FindInterfaceType(interfaceTypeName))
        {
            const YamlNodePtr properties = (*type)->Find(kPropertiesKey);
            if (properties && properties->IsMap())
            {
                for (const auto& property : properties->GetMap())                
                {
                    const YamlNodePtr propertyTypeNode = property.second->Find(kDatatypeKey );
                    if (propertyTypeNode && propertyTypeNode->IsScalar() && propertyTypeNode->GetScalar() == kBooleanType)
                    {
                        propertiesWithBooleanType.insert(std::make_pair(property.first, propertyTypeNode->GetScalar()));
                    }
                }
            }
        }

        for (const YamlNodePtr& item : dataInterfaces->GetSequence())
        {
            if (!item || !item->IsMap())
            {
                error = "Each collection item must be a mapping.";
                return false;
            }
            // in scheduling it is functionName
            const std::string itemFunctionName = item->Find(kFunctionNameKey) ? item->Find(kFunctionNameKey)->GetScalar() : "<unknown>";               
            const std::string itemName = item->Find(kNameKey) ? item->Find(kNameKey)->GetScalar() : itemFunctionName;            
            for (const auto& property : item->GetMap())
            {
                const auto it = propertiesWithBooleanType.find(property.first.c_str());
                if (it != propertiesWithBooleanType.end())
                {
                    if (property.second->GetScalar() != kTrueKey && property.second->GetScalar() != kFalseKey)
                    {
                        error = property.first + " = " + property.second->GetScalar() +
                                " but must be either '" + std::string(kTrueKey) + "' or '" + std::string(kFalseKey) + "'. (" + itemName + ")";
                        return false;
                    }
                }
            }
        }
        return true;
    }
    
    bool ValidateFunction::ValidateMandatory(const YamlNodePtr& dataInterfaces, const std::string& interfaceTypeName,
                                         const MetaModel& metaModel, std::string& error)
    {
        std::map<std::string, std::string> propertiesWithMandatory;
        if (const YamlNodePtr* const type = metaModel.FindInterfaceType(interfaceTypeName))
        {
            const YamlNodePtr properties = (*type)->Find(kPropertiesKey);
            if (properties && properties->IsMap())
            {
                for (const auto& property : properties->GetMap())                
                {
                    const YamlNodePtr mandatoryNode = property.second->Find(kMandatoryKey);
                    if (mandatoryNode && mandatoryNode->IsScalar() && mandatoryNode->GetScalar() == kTrueKey)
                    {
                        propertiesWithMandatory.insert(std::make_pair(property.first, mandatoryNode->GetScalar()));
                    }
                }
            }
        }

        for (const YamlNodePtr& item : dataInterfaces->GetSequence())
        {
            if (!item || !item->IsMap())
            {
                error = "Each collection item must be a mapping.";
                return false;
            }

            // all mandatory properties must be present in the item
            for (const auto& property : propertiesWithMandatory)
            {
                if (SkipCertainPropertiesFromSyntaxCheck(property.first, false, true))
                {
                    continue;
                }                
                if (!item->Find(property.first))
                {
                    error = property.first + " is missing but property is mandatory. (" + (item->Find(kNameKey) ? item->Find(kNameKey)->GetScalar() : "<unknown>") + ")";
                    return false;
                }
            }

            // in scheduling it is functionName
            const std::string itemFunctionName = item->Find(kFunctionNameKey) ? item->Find(kFunctionNameKey)->GetScalar() : "<unknown>";            
            const std::string itemName = item->Find(kNameKey) ? item->Find(kNameKey)->GetScalar() : itemFunctionName;
            for (const auto& property : item->GetMap())
            {
                if (SkipCertainPropertiesFromSyntaxCheck(property.first, false, true))
                {
                    continue;
                }

                const auto it = propertiesWithMandatory.find(property.first.c_str());
                if (it != propertiesWithMandatory.end())
                {
                    if (property.second->GetScalar() == "" || property.second->GetScalar() == " ")
                    {
                        error = property.first + " is empty but property is mandatory. (" + itemName + ")";
                        return false;
                    }
                }
            }
        }        
        return true;
    }

    bool ValidateFunction::ValidateType(const YamlNodePtr& functionSpecification, const YamlNodePtr& dataInterfaces, 
                                        const MetaModel& metaModel, std::string& error)
    {
        for (const YamlNodePtr& item : dataInterfaces->GetSequence())
        {
            if (!item || !item->IsMap())
            {
                error = "Each collection item must be a mapping.";
                return false;
            }
            // in scheduling it is functionName
            const std::string itemFunctionName = item->Find(kFunctionNameKey) ? item->Find(kFunctionNameKey)->GetScalar() : "<unknown>";               
            const std::string itemName = item->Find(kNameKey) ? item->Find(kNameKey)->GetScalar() : itemFunctionName;  
            const std::string itemMin = item->Find(FunctionSpecification::kMinKey) ? item->Find(FunctionSpecification::kMinKey)->GetScalar() : "";
            const std::string itemMax = item->Find(FunctionSpecification::kMaxKey) ? item->Find(FunctionSpecification::kMaxKey)->GetScalar() : "";
            const std::string itemDefault = item->Find(FunctionSpecification::kDefaultValueKey) ? item->Find(FunctionSpecification::kDefaultValueKey)->GetScalar() : "";                        
            const std::string itemDataType = item->Find(FunctionSpecification::kDataTypeKey) ? item->Find(FunctionSpecification::kDataTypeKey)->GetScalar() : "";
            if (itemDataType == FunctionSpecification::kFloatDataType)
            {                
                if (!ValidateFloatType(itemName, itemDefault, itemMin, itemMax, error))
                {
                    return false;
                }   
            }
            if ((itemDataType == FunctionSpecification::kInt8DataType ) || (itemDataType == FunctionSpecification::kUInt8DataType ) 
               || (itemDataType == FunctionSpecification::kInt16DataType ) || (itemDataType == FunctionSpecification::kUInt16DataType ) 
               || (itemDataType == FunctionSpecification::kInt32DataType ) || (itemDataType == FunctionSpecification::kUInt32DataType )
               || (itemDataType == FunctionSpecification::kInt64DataType ) || (itemDataType == FunctionSpecification::kUInt64DataType ))               
            {                
                if (!ValidateintegerType(itemName, itemDefault, itemMin, itemMax, error))
                {
                    return false;
                }   
            }
            if (itemDataType == FunctionSpecification::kDoubleDataType) 
            {                
                if (!ValidateDoubleType(itemName, itemDefault, itemMin, itemMax, error))
                {
                    return false;
                }   
            }
            if ((itemDataType == FunctionSpecification::kBoolDataType) || (itemDataType == kBooleanType))
            {                
                if (!ValidateBooleanType(itemName, itemDefault, itemMin, itemMax, error))
                {
                    return false;
                }   
            }
            const std::string enumRef = item->Find(kEnumRefKey) ? item->Find(kEnumRefKey)->GetScalar() : "";
            if (!enumRef.empty())
            {
                if (!ValidateDefaultValueEnum(itemName, functionSpecification, itemDefault, enumRef, metaModel, error))
                {
                    return false;
                }
            }

            if (!ValidateCertainProperties(item, itemName, error))
            {     
                return false;
            }            
        }  

        return true;
    }

    bool ValidateFunction::ValidateCertainProperties(const YamlNodePtr& node, const std::string& nodeName, std::string& error )
    {
        // signal related properties
        const std::string itemPrecision = node->Find(FunctionSpecification::kPrecisionKey) ? node->Find(FunctionSpecification::kPrecisionKey)->GetScalar() : "";
        if (!Isinteger(itemPrecision) && !IsFloat(itemPrecision) && !IsDouble(itemPrecision))
        {
            error = nodeName + ":\n\n" + FunctionSpecification::kPrecisionKey + " must be integer/float/double: "  + itemPrecision;        
            return false;
        }
        const std::string itemMinUpdatePeriodMs = node->Find(FunctionSpecification::kMinUpdatePeriodMsKey) ? node->Find(FunctionSpecification::kMinUpdatePeriodMsKey)->GetScalar() : "";            
        if (!Isinteger(itemMinUpdatePeriodMs))
        {
            error = nodeName + ":\n\n" + FunctionSpecification::kMinUpdatePeriodMsKey + " must be integer: "  + itemMinUpdatePeriodMs;        
            return false;
        }
        // scheduling related properties
        const std::string itemStackSizeBytes = node->Find(FunctionSpecification::kStackSizeBytesKey) ? node->Find(FunctionSpecification::kStackSizeBytesKey)->GetScalar() : "";              
        if (!Isinteger(itemStackSizeBytes))
        {
            error = nodeName + ":\n\n" + FunctionSpecification::kStackSizeBytesKey + " must be integer: "  + itemStackSizeBytes;        
            return false;
        }          
        const std::string itemRunType = node->Find(FunctionSpecification::kRunTypeKey) ? node->Find(FunctionSpecification::kRunTypeKey)->GetScalar() : "";              
        const std::string itemCycleTimeMs = node->Find(FunctionSpecification::kCycleTimeMsKey) ? node->Find(FunctionSpecification::kCycleTimeMsKey)->GetScalar() : "";   
        if (!Isinteger(itemCycleTimeMs))
        {
            error = nodeName + ":\n\n" + FunctionSpecification::kCycleTimeMsKey + " must be integer: "  + itemCycleTimeMs;        
            return false;
        }  
        if (itemRunType == FunctionSpecification::kRunTypeCyclic)
        {
            uint32_t cycleTime = 0;
            try
            {
                size_t pos;
                cycleTime = std::stoi(itemCycleTimeMs, &pos);
                
                if ( pos != itemCycleTimeMs.length()) // Ensure the entire string was parsed
                {
                    cycleTime = 0;
                }
            }
            catch (...)
            {
            }
            if (cycleTime == 0)
            {
                error = nodeName + ":\n\n'" + FunctionSpecification::kCycleTimeMsKey + "' must be specified for '" + FunctionSpecification::kRunTypeCyclic + "' run type";        
                return false;
            }
        }
        else if (!(itemRunType == FunctionSpecification::kRunTypeCyclic) && !itemCycleTimeMs.empty())
        {
            error = nodeName + ":\n\n'" + FunctionSpecification::kCycleTimeMsKey + "' requires '" + FunctionSpecification::kRunTypeCyclic + "' run type";        
            return false;
        }


        // Error interface related properties
        const std::string itemMaturationTimeMs = node->Find(FunctionSpecification::kMaturationTimeMsKey) ? node->Find(FunctionSpecification::kMaturationTimeMsKey)->GetScalar() : "";              
        if (!Isinteger(itemMaturationTimeMs))
        {
            error = nodeName + ":\n\n" + FunctionSpecification::kMaturationTimeMsKey + " must be integer: "  + itemMaturationTimeMs;        
            return false;
        }  
        const std::string itemresetTimeMs = node->Find(FunctionSpecification::kResetTimeMsKey) ? node->Find(FunctionSpecification::kResetTimeMsKey)->GetScalar() : "";
        if (!Isinteger(itemresetTimeMs))
        {
            error = nodeName + ":\n\n" + FunctionSpecification::kResetTimeMsKey + " must be integer: "  + itemresetTimeMs;        
            return false;
        } 

        return true;
    }

    bool ValidateFunction::ValidateBooleanType(const std::string& itemName, const std::string& defaultValue,
                         const std::string& min, const std::string& max, std::string& error )
    {
        if (IsBoolean(defaultValue) && IsBoolean(min) && IsBoolean(max))
        {
            return true;
        }

        error = itemName + ":\nall values must be boolean\n\n" + min + " (min), " + max + " (max), " + defaultValue + " (default)"; 
        error +=  + "\n\naccepted boolean values are true, false, 1, 0, yes, no";          
        return false;
    }    

    bool ValidateFunction::IsBoolean(const std::string& str)
    {
        if (str.empty() || str == "null")
        {
            return true;
        }

        return str == "true" || str == "false" || str == "1" || str == "0" || str == "yes" || str == "no";
    }

    bool ValidateFunction::ValidateFloatType(const std::string& itemName, const std::string& defaultValue,
                         const std::string& min, const std::string& max, std::string& error )
    {
        if (IsFloat(defaultValue) && IsFloat(min) && IsFloat(max))
        {
            if (!IsLargerThanFloat(max, min))
            {
                error = itemName + ":\nmax should be greater than min\n\n" + max + " (max), " + min + " (min)";  
                return false;
            }
            return true;
        }

        error = itemName + ":\nall values must be empty or float\n\n" + min + " (min), " + max + " (max), " + defaultValue + " (default)";  
        return false;
    }

    bool ValidateFunction::IsFloat(const std::string& str)
    {
        if (str.empty() || str == "null")
        {
            return true;
        }

        try
        {
            size_t pos;
            std::stof(str, &pos);
            
            return pos == str.length(); // Ensure the entire string was parsed
        }
        catch (...)
        {
            return false;
        }
    }
    
    bool ValidateFunction::IsLargerThanFloat(const std::string& strMax, const std::string& strMin)
    {   
        if (strMax.empty() || strMax == "null" || strMin.empty() || strMin == "null")
        {
            return true;
        }
        try
        {
            return std::stof(strMax) > std::stof(strMin);
        }
        catch (...)
        {
            return false;
        }
    }

    bool ValidateFunction::ValidateintegerType(const std::string& itemName, const std::string& defaultValue,
                         const std::string& min, const std::string& max, std::string& error )
    {
        if (Isinteger(defaultValue) && Isinteger(min) && Isinteger(max))
        {
            if (!IsLargerThanInteger(max, min))
            {
                error = itemName + ":\nmax should be greater than min\n\n" + max + " (max), " + min + " (min)";  
                return false;
            }            
            return true;
        }

        error = itemName + ":\nall values must be empty or integer\n\n" + min + " (min), " + max + " (max), " + defaultValue + " (default)";          
        return false;
    }    
    
    bool ValidateFunction::Isinteger(const std::string& str)
    {
        if (str.empty() || str == "null")
        {
            return true;
        }

        try
        {
            size_t pos;
            std::stoi(str, &pos);
            
            return pos == str.length(); // Ensure the entire string was parsed
        }
        catch (...)
        {
            return false;
        }
    }   

    bool ValidateFunction::IsLargerThanInteger(const std::string& strMax, const std::string& strMin)
    {   
        if (strMax.empty() || strMax == "null" || strMin.empty() || strMin == "null")
        {
            return true;
        }
        try
        {
            return std::stoi(strMax) > std::stoi(strMin);
        }
        catch (...)
        {
            return false;
        }
    }

    bool ValidateFunction::ValidateDoubleType(const std::string& itemName, const std::string& defaultValue,
                         const std::string& min, const std::string& max, std::string& error )
    {
        if (IsDouble(defaultValue) && IsDouble(min) && IsDouble(max))
        {
            if (!IsLargerThanDouble(max, min))
            {
                error = itemName + ":\nmax should be greater than min\n\n" + max + " (max), " + min + " (min)";  
                return false;
            }
            return true;
        }

        error = itemName + ":\nall values must be empty or double\n\n" + min + " (min), " + max + " (max), " + defaultValue + " (default)";        
        return false;
    }    
    
    bool ValidateFunction::IsDouble(const std::string& str)
    {
        if (str.empty() || str == "null")
        {
            return true;
        }

        try
        {
            size_t pos;
            std::stod(str, &pos);
            
            return pos == str.length(); // Ensure the entire string was parsed
        }
        catch (...)
        {
            return false;
        }
    }     
    
    bool ValidateFunction::IsLargerThanDouble(const std::string& strMax, const std::string& strMin)
    {   
        if (strMax.empty() || strMax == "null" || strMin.empty() || strMin == "null")
        {
            return true;
        }        
        try
        {
            return std::stod(strMax) > std::stod(strMin);
        }
        catch (...)
        {
            return false;
        }
    }
    
    bool ValidateFunction::SkipCertainPropertiesFromSyntaxCheck(const std::string& property, bool enumCheck, bool mandatoryCheck)
    {
        if (enumCheck || mandatoryCheck)
        {
            if ((property == kExecutionResultKey) || (property == kSupervisionKey))
            {
                return true;
            }
        }            

        return false;
    }

    bool ValidateFunction::IsDigit(const std::string& str) const
    {
        if (str.empty() || str == "null")
        {
            return true;
        }

        for (const char c : str)
        {
            if (!std::isdigit(static_cast<unsigned char>(c)))
            {
                return false;
            }
        }
        return true;
    }

    std::vector<std::pair<std::string, std::vector<std::string>>> ValidateFunction::GetEnums(const YamlNodePtr functionSpecification) const
    {
        std::vector<std::pair<std::string, std::vector<std::string>>> result;
        const YamlNodePtr enums = functionSpecification ? functionSpecification->Find(kEnumsKey) : nullptr;
        if (!enums || !enums->IsMap())
        {
            return result;
        }
        for (const auto& entry : enums->GetMap())
        {
            YamlNodePtr valueList = entry.second;
            if (valueList && valueList->IsMap())
            {
                valueList = valueList->Find(kEnumValuesKey);
            }
            std::vector<std::string> values;
            if (valueList && valueList->IsSequence())
            {
                for (const YamlNodePtr& value : valueList->GetSequence())
                {
                    if (value && value->IsScalar())
                    {
                        values.push_back(value->GetScalar());
                    }
                }
            }
            result.emplace_back(entry.first, std::move(values));
        }
        return result;
    }
} // namespace afd
