#pragma once

#include <string>
#include <vector>

/** 프로그램이 켜지는 동안 구간마다 걸린 시간을 모은다. 기준은 Windows가 프로세스를 만든 때라
    실행 파일과 DLL을 읽는 시간도 들어간다. 화면 스레드에서만 부른다.

    평소처럼 켜면 창이 처음 그려진 뒤 logs/startup.jsonl에 한 줄로 남는다 (MainComponent).
    켜는 것이 느릴 때 어느 구간이 느린지 보려는 것이다. */
namespace startuptrace
{

struct Mark
{
    std::string name;
    double ms = 0.0;    // 프로세스가 만들어진 뒤로 흐른 시간
};

/** 프로세스가 만들어진 뒤로 흐른 시간(ms). */
double now();

/** 지금을 이 이름으로 적는다. 같은 이름은 처음 것만 남긴다. */
void mark (const char* name);

const std::vector<Mark>& marks();

/** Windows가 켜진 뒤로 흐른 시간(초). 부팅하고 처음 켠 것인지 가늠하는 데 쓴다. */
double secondsSinceBoot();

}
