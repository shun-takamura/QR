#include "PathManager.h"
#include <filesystem>
#include <iostream>

namespace ArcanaEngine {

const std::wstring& PathManager::GetResourceDir() {
    
    static const std::wstring kPath =L"Resources/";
    return kPath;
}

const std::wstring& PathManager::GetShaderDir() {  
   // Resourcesの後ろにShadersを連結 
   static const std::wstring kPath = GetResourceDir()+ L"Shaders/";  
   return kPath;  
}

} // namespace ArcanaEngine
