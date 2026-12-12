#pragma once
inline void vTaskDelay(int){}
inline void vTaskDelete(void*){}
inline int xTaskCreate(void (*)(void*),const char*,int,void*,int,void*){return 1;}
