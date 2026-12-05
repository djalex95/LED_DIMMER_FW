from pathlib import Path
r=Path(__file__).parent/'generated'
p=r/'main.c';s=p.read_text(encoding='utf-8-sig')
if '#include "dimmer_config.h"' not in s:s=s.replace('#include "main.h"','#include "main.h"\n#include "dimmer_config.h"\n#include "dimmer_rtos.h"')
if '#include "dimmer_rtos.h"' not in s:s=s.replace('#include "main.h"','#include "main.h"\n#include "dimmer_rtos.h"')
if 'DimmerRtosStart();' not in s:
 assert 'while (1) {}' in s
 s=s.replace('while (1) {}','if (dimmer_apply_pwm_frequency() != HAL_OK)\n    {\n      DimmerFaultStop(3U);\n    }\n    DimmerRtosStart();')
s=s.replace('    if (dimmer_apply_pwm_frequency() != HAL_OK)\n    {\n      return (-1);\n    }\n', '')
p.write_text(s,encoding='utf-8')
p=r/'generated/middleware/mx_freertos_app.c';s=p.read_text(encoding='utf-8-sig')
if '#include "dimmer_rtos.h"' not in s:s=s.replace('#include "mx_freertos_app.h"','#include "mx_freertos_app.h"\n#include "dimmer_rtos.h"')
for name in ['Can','Ble','Control']:
 marker=f'/* Infinite loop executing {name}Task functionality. */'
 if marker in s:s=s.replace(marker,f'Dimmer{name}Task(pvParameters);')
 assert f'Dimmer{name}Task(pvParameters);' in s
s=s.replace('for( ;; );','DimmerFaultStop(4U);')
p.write_text(s,encoding='utf-8')
p=r/'CMakeLists.txt';s=p.read_text(encoding='utf-8-sig')
if 'app/dimmer_rtos.c' not in s:s+='\n# Application-owned FreeRTOS tasks; restore with integrate_freertos.py after regeneration.\ntarget_sources(${CMAKE_PROJECT_NAME} PRIVATE app/dimmer_rtos.c)\ntarget_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/app)\n'
p.write_text(s,encoding='utf-8')
print('FreeRTOS scheduler, task bodies and stack-overflow fault handler integrated')

# CubeMX2 exports Heap_4 even when dynamic allocation is disabled.
p=r/'CMakeLists.txt';s=p.read_text(encoding='utf-8-sig')
s=s.split('# Static-only FreeRTOS:')[0].rstrip()+'\n'
p.write_text(s,encoding='utf-8')
p=r/'cmake/components.cmake';s=p.read_text(encoding='utf-8-sig')
s='\n'.join(line for line in s.splitlines() if not ('list(APPEND CMSIS_COMPONENTS_LIST' in line and '#Cgroup:FreeRTOS#Csub:MemMang#' in line))+'\n'
p.write_text(s,encoding='utf-8')

# Generated FreeRTOS init condition depends on Heap_4; include task source explicitly.
p=r/'CMakeLists.txt';s=p.read_text()
if 'PRIVATE generated/middleware/mx_freertos_app.c' not in s:
 s+='target_sources(${CMAKE_PROJECT_NAME} PRIVATE generated/middleware/mx_freertos_app.c)\n'
p.write_text(s,encoding='utf-8')
