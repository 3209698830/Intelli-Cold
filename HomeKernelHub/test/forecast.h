#ifndef FORECAST_H
#define FORECAST_H

typedef struct {
    char *city;
    char *text;
    char *temperature;
} forecast_result;

forecast_result *forecast();

#endif
