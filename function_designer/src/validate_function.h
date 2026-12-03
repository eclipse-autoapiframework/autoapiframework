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
 
#ifndef AFD_VALIDATE_FUNCTION_H
#define AFD_VALIDATE_FUNCTION_H

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "meta_model.h"
#include "yaml_node.h"

namespace afd 
{
    class ValidateFunction
    {
    public:
        /// Runs the Python validation (validate_afs.py) on the file at the given path.
        /// @param afsPath  Path of the .afs file to validate (UTF-8).
        /// @param output   Lines written by the validation (stdout and stderr).
        /// @return Exit code of the validation (0 = valid).
        /// The caller provides the runner, so this class does not depend on how the
        /// process is started (wxWidgets in the GUI, nothing in the command-line tool).
        using PythonRunner = std::function<int(const std::string& afsPath, std::vector<std::string>& output)>;

        bool SyntaxCheckIsOK(const MetaModel& metaModel, const std::string& content, std::string& error);

        /// Independent counterpart of SyntaxCheckIsOK: validates the same content with the
        /// Python validation. The content is written to a temporary file, so unsaved changes
        /// are validated as well.
        /// @param content  Text of the function specification (as for SyntaxCheckIsOK).
        /// @param runner   Starts the Python validation; empty if Python is not available.
        /// @param error    Error lines reported by the validation.
        /// @return true if the validation passed.
        bool PythonCheckIsOK(const std::string& content, const PythonRunner& runner, std::string& error);
    
    private:
        bool HeaderSyntaxCheck(const YamlNodePtr& root, std::string& error);
        bool ValidateEnumDefinitions(const YamlNodePtr& root, const MetaModel& metaModel, std::string& error);
        bool InterfaceTypesSyntaxCheck(const YamlNodePtr& root, const MetaModel& metaModel, std::string& error);
        bool SyntaxCheckForSequence(const YamlNodePtr& node, const std::string& key, std::string& error, const std::string& displayName);
        bool ValidateParameterNames(const YamlNodePtr& parameters, std::string& error);
        bool ValidatePropertyExists(const YamlNodePtr& dataInterfaces, const std::string& interfaceTypeName, const MetaModel& metaModel, std::string& error);
        bool ValidateProperties(const YamlNodePtr& functionSpecification, const YamlNodePtr& dataInterfaces, const std::string& interfaceTypeName, const MetaModel& metaModel, std::string& error);
        bool ValidateEnums(const YamlNodePtr& dataInterfaces, const std::string& interfaceTypeName, const MetaModel& metaModel, std::string& error);
        bool ValidateDefaultValueEnum(const std::string& itemName, const YamlNodePtr& functionSpecification, const std::string& defaultValue, 
                                      const std::string& enumName,const MetaModel& metaModel, std::string& error);
        bool ValidateSupervision(const YamlNodePtr& dataInterfaces, std::string& error);
        bool ValidateFunctionExecutionOrder(const YamlNodePtr& scheduling, std::string& error);

        bool ValidateBoolean(const YamlNodePtr& dataInterfaces, const std::string& interfaceTypeName, const MetaModel& metaModel, std::string& error);        
        bool ValidateMandatory(const YamlNodePtr& dataInterfaces, const std::string& interfaceTypeName, const MetaModel& metaModel, std::string& error);        
        bool ValidateType(const YamlNodePtr& functionSpecification, const YamlNodePtr& dataInterfaces, const MetaModel& metaModel, std::string& error);    
        bool ValidateBooleanType(const std::string& itemName, const std::string& defaultValue, const std::string& min, const std::string& max, std::string& error );      
        bool IsBoolean(const std::string& str);         
        bool ValidateFloatType(const std::string& itemName, const std::string& defaultValue, const std::string& min, const std::string& max, std::string& error );
        bool IsFloat(const std::string& str);
        bool IsLargerThanFloat(const std::string& strMax, const std::string& strMin);        
        bool ValidateintegerType(const std::string& itemName, const std::string& defaultValue, const std::string& min, const std::string& max, std::string& error );        
        bool Isinteger(const std::string& str);       
        bool IsLargerThanInteger(const std::string& strMax, const std::string& strMin);             
        bool ValidateDoubleType(const std::string& itemName, const std::string& defaultValue, const std::string& min, const std::string& max, std::string& error );
        bool IsDouble(const std::string& str);
        bool IsLargerThanDouble(const std::string& strMax, const std::string& strMin); 
        bool SkipCertainPropertiesFromSyntaxCheck(const std::string& property, bool enumCheck, bool mandatoryCheck);     
        bool ValidateCertainProperties(const YamlNodePtr& node, const std::string& nodeName, std::string& error );
        bool SkipASILProperty(const YamlNodePtr& item, const std::string& interfaceTypeName);
        bool IsDigit(const std::string& str) const;       
        
        std::vector<std::pair<std::string, std::vector<std::string>>> GetEnums(const YamlNodePtr functionSpecification) const;
        std::string ExtractPythonErrors(const std::vector<std::string>& output) const;
    };
} // namespace afd

#endif // AFD_VALIDATE_FUNCTION_H
