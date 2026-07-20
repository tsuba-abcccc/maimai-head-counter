#include <M5Unified.h>
#include <M5GFX.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <cstring>

// ==================================================
// Wi-Fi、服务器、设备编号
// ==================================================

const char* WIFI_DEER_SSID = "DEER";
const char* WIFI_DEER_PASSWORD = "88888888";

const char* WIFI_TESTABC_SSID = "Testabc";
const char* WIFI_TESTABC_PASSWORD = "18722299009";

const char* COUNTER_API =
    "http://abcccc.top:8080/api/counter";

const char* API_HOST = "abcccc.top";
static const uint16_t API_PORT = 8080;

const char* DEVICE_ID = "m5-counter-01";

// 最多保存20个开放网络
static const int MAX_OPEN_NETWORKS = 20;

// 每个网络等待8秒
static const uint32_t WIFI_CONNECT_TIMEOUT = 8000;

// ==================================================
// 人数限制
// ==================================================

static const int32_t MAX_PER_MACHINE = 20;

// ==================================================
// 计数器
// ==================================================

enum SelectedCounter
{
    SELECT_LEFT,
    SELECT_RIGHT
};

static SelectedCounter selectedCounter = SELECT_LEFT;
static SelectedCounter blueHoldTarget = SELECT_LEFT;

static int32_t leftCount = 0;
static int32_t rightCount = 0;

// ==================================================
// 屏幕
// ==================================================

static int32_t screenWidth = 0;
static int32_t screenHeight = 0;

// 竖屏界面尺寸。集中放在这里，后续调整会更方便。
static const int HEADER_HEIGHT = 30;
static const int STATUS_HEIGHT = 28;
static const int CARD_GAP = 4;
static const int HINT_AREA_HEIGHT = 38;

// ==================================================
// 网络和同步状态
// ==================================================

static bool uploadPending = false;

static uint32_t lastUploadAttempt = 0;
static uint32_t lastReconnectAttempt = 0;
static uint32_t lastBatteryRefresh = 0;
static uint32_t lastServerRefresh = 0;

// 每10秒读取一次服务器，同时作为在线心跳
static const uint32_t SERVER_REFRESH_INTERVAL = 10000;

// ==================================================
// 开放网络信息
// ==================================================

struct OpenWiFiInfo
{
    String ssid;
    int32_t rssi;
    int32_t channel;
    uint8_t bssid[6];
};

static OpenWiFiInfo openNetworks[MAX_OPEN_NETWORKS];
static int openNetworkCount = 0;

// ==================================================
// 长按状态
// ==================================================

static const uint32_t LONG_PRESS_TIME = 3000;
static const uint32_t COUNTDOWN_START_TIME = 300;

// 蓝键长按
static bool blueHoldActive = false;
static bool blueLongHandled = false;
static uint32_t blueHoldStarted = 0;
static int blueLastRemaining = -1;

// 右键长按
static bool sideHoldActive = false;
static bool sideLongHandled = false;
static uint32_t sideHoldStarted = 0;
static uint32_t suppressSideClickUntil = 0;
static int sideLastRemaining = -1;

// ==================================================
// 颜色
// ==================================================

const uint16_t COLOR_BACKGROUND = 0x0841;
const uint16_t COLOR_HEADER = 0x032D;
const uint16_t COLOR_CARD = 0x18E3;
const uint16_t COLOR_SELECTED = 0x04D3;
const uint16_t COLOR_SELECTED_BORDER = TFT_CYAN;
const uint16_t COLOR_TOTAL = 0x4208;

// ==================================================
// 基础函数
// ==================================================

int32_t totalCount()
{
    return leftCount + rightCount;
}

int32_t& getCounter(SelectedCounter target)
{
    if (target == SELECT_LEFT)
    {
        return leftCount;
    }

    return rightCount;
}

const char* getSelectedName()
{
    if (selectedCounter == SELECT_LEFT)
    {
        return "左机人数";
    }

    return "右机人数";
}

bool readJsonInteger(
    const String& json,
    const char* key,
    int32_t& result)
{
    String keyword =
        "\"" + String(key) + "\"";

    int keyPosition = json.indexOf(keyword);

    if (keyPosition < 0)
    {
        return false;
    }

    int colonPosition =
        json.indexOf(':', keyPosition);

    if (colonPosition < 0)
    {
        return false;
    }

    int start = colonPosition + 1;

    while (
        start < json.length() &&
        (
            json[start] == ' ' ||
            json[start] == '\t'
        )
    )
    {
        ++start;
    }

    int end = start;

    if (
        end < json.length() &&
        json[end] == '-'
    )
    {
        ++end;
    }

    while (
        end < json.length() &&
        isDigit(json[end])
    )
    {
        ++end;
    }

    if (end == start)
    {
        return false;
    }

    result =
        json.substring(start, end).toInt();

    return true;
}

// ==================================================
// 标题栏和电量
// ==================================================

void drawHeader()
{
    bool isCharging =
        M5.Power.isCharging();

    int32_t batteryLevel =
        M5.Power.getBatteryLevel();

    M5.Display.fillRect(
        0,
        0,
        screenWidth,
        HEADER_HEIGHT,
        COLOR_HEADER
    );

    M5.Display.setFont(
        &fonts::efontCN_16_b
    );

    M5.Display.setTextDatum(
        textdatum_t::middle_left
    );

    M5.Display.setTextColor(
        TFT_WHITE,
        COLOR_HEADER
    );

    M5.Display.drawString(
        "机厅人数",
        6,
        HEADER_HEIGHT / 2
    );

    // 充电时隐藏电量
    if (
        isCharging ||
        batteryLevel < 0 ||
        batteryLevel > 100
    )
    {
        return;
    }

    uint16_t batteryColor;

    if (batteryLevel <= 20)
    {
        batteryColor = TFT_RED;
    }
    else if (batteryLevel <= 50)
    {
        batteryColor = TFT_YELLOW;
    }
    else
    {
        batteryColor = TFT_GREEN;
    }

    M5.Display.setFont(
        &fonts::FreeSansBold12pt7b
    );

    M5.Display.setTextDatum(
        textdatum_t::middle_right
    );

    M5.Display.setTextColor(
        batteryColor,
        COLOR_HEADER
    );

    M5.Display.drawString(
        String(batteryLevel) + "%",
        screenWidth - 5,
        HEADER_HEIGHT / 2
    );
}

void refreshBatteryDisplay()
{
    uint32_t now = millis();

    if (
        now - lastBatteryRefresh >=
        5000
    )
    {
        lastBatteryRefresh = now;
        drawHeader();
    }
}

// ==================================================
// 状态栏
// ==================================================

void drawStatus(
    const String& message,
    uint16_t color)
{
    int statusY =
        screenHeight - STATUS_HEIGHT;

    M5.Display.fillRect(
        0,
        statusY,
        screenWidth,
        STATUS_HEIGHT,
        TFT_BLACK
    );

    M5.Display.setFont(
        &fonts::efontCN_16_b
    );

    // 长状态文字自动退回小一档，避免在窄屏上被截断。
    if (M5.Display.textWidth(message) > screenWidth - 6)
    {
        M5.Display.setFont(
            &fonts::efontCN_12
        );
    }

    M5.Display.setTextDatum(
        textdatum_t::middle_center
    );

    M5.Display.setTextColor(
        color,
        TFT_BLACK
    );

    M5.Display.drawString(
        message,
        screenWidth / 2,
        statusY + STATUS_HEIGHT / 2
    );
}

// ==================================================
// 计数器卡片
// ==================================================

void drawCounterCard(
    int y,
    int height,
    const char* title,
    int32_t value,
    bool selected,
    bool totalCard)
{
    const int x = 8;
    const int width = screenWidth - 16;

    uint16_t background;
    uint16_t borderColor;

    if (totalCard)
    {
        background = COLOR_TOTAL;
        borderColor = TFT_ORANGE;
    }
    else if (selected)
    {
        background = COLOR_SELECTED;
        borderColor = COLOR_SELECTED_BORDER;
    }
    else
    {
        background = COLOR_CARD;
        borderColor = TFT_DARKGREY;
    }

    M5.Display.fillRoundRect(
        x,
        y,
        width,
        height,
        7,
        background
    );

    M5.Display.drawRoundRect(
        x,
        y,
        width,
        height,
        7,
        borderColor
    );

    int centerY = y + height / 2;

    if (selected && !totalCard)
    {
        M5.Display.fillCircle(
            x + 9,
            centerY,
            3,
            TFT_WHITE
        );
    }

    M5.Display.setFont(
        &fonts::efontCN_16_b
    );

    M5.Display.setTextDatum(
        textdatum_t::middle_left
    );

    M5.Display.setTextColor(
        TFT_WHITE,
        background
    );

    M5.Display.drawString(
        title,
        x + (selected ? 16 : 8),
        centerY
    );

    M5.Display.setFont(
        &fonts::DejaVu24
    );

    M5.Display.setTextDatum(
        textdatum_t::middle_right
    );

    M5.Display.setTextColor(
        totalCard
            ? TFT_YELLOW
            : TFT_WHITE,
        background
    );

    M5.Display.drawString(
        String(value),
        x + width - 7,
        centerY
    );
}

// ==================================================
// 完整界面
// ==================================================

void drawDashboard()
{
    M5.Display.fillScreen(
        COLOR_BACKGROUND
    );

    drawHeader();

    const int contentTop = HEADER_HEIGHT + 4;
    const int footerTop =
        screenHeight - STATUS_HEIGHT - HINT_AREA_HEIGHT;

    int availableHeight =
        footerTop - contentTop;

    int cardHeight =
        (availableHeight - CARD_GAP * 2) / 3;

    int leftY = contentTop;
    int rightY =
        leftY + cardHeight + CARD_GAP;
    int totalY =
        rightY + cardHeight + CARD_GAP;

    drawCounterCard(
        leftY,
        cardHeight,
        "左机",
        leftCount,
        selectedCounter == SELECT_LEFT,
        false
    );

    drawCounterCard(
        rightY,
        cardHeight,
        "右机",
        rightCount,
        selectedCounter == SELECT_RIGHT,
        false
    );

    drawCounterCard(
        totalY,
        cardHeight,
        "合计",
        totalCount(),
        false,
        true
    );

    M5.Display.setFont(
        &fonts::efontCN_14_b
    );

    M5.Display.setTextDatum(
        textdatum_t::middle_center
    );

    M5.Display.setTextColor(
        TFT_CYAN,
        COLOR_BACKGROUND
    );

    M5.Display.drawString(
        "蓝键+1  长按清零",
        screenWidth / 2,
        footerTop + 10
    );

    M5.Display.setTextColor(
        TFT_WHITE,
        COLOR_BACKGROUND
    );

    M5.Display.drawString(
        "右键切换  双击-1",
        screenWidth / 2,
        footerTop + 27
    );
}

// ==================================================
// Wi-Fi辅助函数
// ==================================================

bool waitForWiFi(uint32_t timeoutMs)
{
    uint32_t started = millis();

    while (
        WiFi.status() != WL_CONNECTED &&
        millis() - started < timeoutMs
    )
    {
        M5.update();
        delay(50);
    }

    return
        WiFi.status() == WL_CONNECTED;
}

bool canReachCounterServer()
{
    if (WiFi.status() != WL_CONNECTED)
    {
        return false;
    }

    WiFiClient client;
    client.setTimeout(2500);

    bool connected =
        client.connect(
            API_HOST,
            API_PORT
        );

    client.stop();

    return connected;
}

void resetWiFiConnection()
{
    WiFi.disconnect(false, true);
    delay(250);
}

bool finishWiFiConnection(
    const String& successMessage,
    bool requireServerAccess)
{
    if (!waitForWiFi(
            WIFI_CONNECT_TIMEOUT))
    {
        return false;
    }

    Serial.print("WiFi SSID: ");
    Serial.println(WiFi.SSID());

    Serial.print("WiFi IP: ");
    Serial.println(WiFi.localIP());

    Serial.print("WiFi RSSI: ");
    Serial.println(WiFi.RSSI());

    if (requireServerAccess)
    {
        drawStatus(
            "正在测试服务器...",
            TFT_YELLOW
        );

        if (!canReachCounterServer())
        {
            Serial.println(
                "WiFi connected, but API is unreachable"
            );

            drawStatus(
                "网络无法访问服务器",
                TFT_ORANGE
            );

            return false;
        }
    }

    WiFi.setAutoReconnect(true);

    drawStatus(
        successMessage,
        TFT_GREEN
    );

    return true;
}

// ==================================================
// 连接已知加密Wi-Fi
// ==================================================

bool connectKnownWiFi(
    const char* ssid,
    const char* password)
{
    resetWiFiConnection();

    drawStatus(
        String("正在连接") + ssid,
        TFT_YELLOW
    );

    WiFi.begin(ssid, password);

    return finishWiFiConnection(
        String(ssid) + "连接成功",
        true
    );
}

// ==================================================
// 连接开放网络
// ==================================================

bool connectOpenWiFi(
    const OpenWiFiInfo& network,
    int number,
    int total)
{
    resetWiFiConnection();

    drawStatus(
        String("尝试开放网络") +
            number +
            "/" +
            total,
        TFT_YELLOW
    );

    /*
     * 使用扫描得到的原始SSID、信道和BSSID。
     * 因此中文SSID不需要写进源代码。
     */
    WiFi.begin(
        network.ssid.c_str(),
        nullptr,
        network.channel,
        network.bssid,
        true
    );

    bool success =
        finishWiFiConnection(
            "开放网络连接成功",
            true
        );

    if (!success)
    {
        resetWiFiConnection();
    }

    return success;
}

// ==================================================
// 开放网络排序
// ==================================================

void sortOpenNetworks()
{
    for (
        int i = 0;
        i < openNetworkCount - 1;
        ++i
    )
    {
        for (
            int j = i + 1;
            j < openNetworkCount;
            ++j
        )
        {
            if (
                openNetworks[j].rssi >
                openNetworks[i].rssi
            )
            {
                OpenWiFiInfo temporary =
                    openNetworks[i];

                openNetworks[i] =
                    openNetworks[j];

                openNetworks[j] =
                    temporary;
            }
        }
    }
}

// ==================================================
// 扫描网络
// ==================================================

int scanAvailableNetworks(
    bool& deerFound,
    bool& testabcFound)
{
    deerFound = false;
    testabcFound = false;
    openNetworkCount = 0;

    drawStatus(
        "正在扫描网络...",
        TFT_YELLOW
    );

    int networkCount =
        WiFi.scanNetworks(false, true);

    Serial.printf(
        "Found %d WiFi networks\n",
        networkCount
    );

    if (networkCount <= 0)
    {
        WiFi.scanDelete();
        return networkCount;
    }

    for (
        int i = 0;
        i < networkCount;
        ++i
    )
    {
        String ssid =
            WiFi.SSID(i);

        Serial.printf(
            "WiFi %d: %s RSSI=%d AUTH=%d\n",
            i,
            ssid.c_str(),
            WiFi.RSSI(i),
            WiFi.encryptionType(i)
        );

        if (ssid == WIFI_DEER_SSID)
        {
            deerFound = true;
        }

        if (ssid == WIFI_TESTABC_SSID)
        {
            testabcFound = true;
        }

        // 只保存普通开放网络
        if (
            WiFi.encryptionType(i) !=
            WIFI_AUTH_OPEN
        )
        {
            continue;
        }

        // 隐藏网络没有SSID，无法自动连接
        if (ssid.length() == 0)
        {
            continue;
        }

        if (
            openNetworkCount >=
            MAX_OPEN_NETWORKS
        )
        {
            continue;
        }

        const uint8_t* bssid =
            WiFi.BSSID(i);

        if (bssid == nullptr)
        {
            continue;
        }

        OpenWiFiInfo& item =
            openNetworks[
                openNetworkCount
            ];

        item.ssid = ssid;
        item.rssi = WiFi.RSSI(i);
        item.channel = WiFi.channel(i);

        memcpy(
            item.bssid,
            bssid,
            6
        );

        ++openNetworkCount;
    }

    WiFi.scanDelete();
    sortOpenNetworks();

    return networkCount;
}

// ==================================================
// 自动连接网络
// ==================================================

bool connectWiFi()
{
    if (
        WiFi.status() == WL_CONNECTED &&
        canReachCounterServer()
    )
    {
        return true;
    }

    lastReconnectAttempt = millis();

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    WiFi.persistent(false);

    resetWiFiConnection();

    bool deerFound = false;
    bool testabcFound = false;

    int scanResult =
        scanAvailableNetworks(
            deerFound,
            testabcFound
        );

    // 1. 优先连接DEER
    if (deerFound)
    {
        if (connectKnownWiFi(
                WIFI_DEER_SSID,
                WIFI_DEER_PASSWORD))
        {
            return true;
        }
    }

    // 2. 然后连接Testabc
    if (testabcFound)
    {
        if (connectKnownWiFi(
                WIFI_TESTABC_SSID,
                WIFI_TESTABC_PASSWORD))
        {
            return true;
        }
    }

    // 3. 按信号强度尝试开放网络
    for (
        int i = 0;
        i < openNetworkCount;
        ++i
    )
    {
        if (connectOpenWiFi(
                openNetworks[i],
                i + 1,
                openNetworkCount))
        {
            return true;
        }
    }

    /*
     * 扫描失败时直接尝试两个已知网络。
     * 如果正常扫描过且没发现，则避免无意义等待。
     */
    if (scanResult <= 0)
    {
        if (connectKnownWiFi(
                WIFI_DEER_SSID,
                WIFI_DEER_PASSWORD))
        {
            return true;
        }

        if (connectKnownWiFi(
                WIFI_TESTABC_SSID,
                WIFI_TESTABC_PASSWORD))
        {
            return true;
        }
    }

    resetWiFiConnection();

    drawStatus(
        "没有可用网络",
        TFT_RED
    );

    return false;
}

// ==================================================
// 下载数据，同时上报终端在线状态
// ==================================================

bool downloadCounters(
    bool showStatus = true)
{
    if (WiFi.status() != WL_CONNECTED)
    {
        return false;
    }

    if (showStatus)
    {
        drawStatus(
            "正在读取数据...",
            TFT_YELLOW
        );
    }

    HTTPClient http;

    http.setTimeout(
        showStatus ? 3500 : 1200
    );

    http.begin(COUNTER_API);

    http.addHeader(
        "X-Device-ID",
        DEVICE_ID
    );

    int statusCode = http.GET();
    String response = http.getString();

    Serial.printf(
        "Download HTTP status: %d\n",
        statusCode
    );

    Serial.println(response);

    if (statusCode != HTTP_CODE_OK)
    {
        http.end();

        if (showStatus)
        {
            drawStatus(
                "数据读取失败",
                TFT_RED
            );
        }

        return false;
    }

    int32_t downloadedLeft;
    int32_t downloadedRight;

    bool leftOk =
        readJsonInteger(
            response,
            "left",
            downloadedLeft
        );

    bool rightOk =
        readJsonInteger(
            response,
            "right",
            downloadedRight
        );

    http.end();

    if (!leftOk || !rightOk)
    {
        if (showStatus)
        {
            drawStatus(
                "服务器数据错误",
                TFT_RED
            );
        }

        return false;
    }

    if (downloadedLeft < 0)
    {
        downloadedLeft = 0;
    }
    else if (
        downloadedLeft >
        MAX_PER_MACHINE
    )
    {
        downloadedLeft =
            MAX_PER_MACHINE;
    }

    if (downloadedRight < 0)
    {
        downloadedRight = 0;
    }
    else if (
        downloadedRight >
        MAX_PER_MACHINE
    )
    {
        downloadedRight =
            MAX_PER_MACHINE;
    }

    bool dataChanged =
        downloadedLeft != leftCount ||
        downloadedRight != rightCount;

    leftCount = downloadedLeft;
    rightCount = downloadedRight;

    if (showStatus || dataChanged)
    {
        drawDashboard();

        drawStatus(
            showStatus
                ? "数据读取成功"
                : "已同步网站数据",
            TFT_GREEN
        );
    }

    return true;
}

// ==================================================
// 上传数据，同时上报终端在线状态
// ==================================================

bool uploadCounters()
{
    if (WiFi.status() != WL_CONNECTED)
    {
        return false;
    }

    HTTPClient http;
    http.setTimeout(3500);
    http.begin(COUNTER_API);

    http.addHeader(
        "X-Device-ID",
        DEVICE_ID
    );

    http.addHeader(
        "Content-Type",
        "application/json"
    );

    String requestBody =
        "{\"left\":" +
        String(leftCount) +
        ",\"right\":" +
        String(rightCount) +
        "}";

    Serial.print("POST body: ");
    Serial.println(requestBody);

    int statusCode =
        http.POST(requestBody);

    String response =
        http.getString();

    Serial.printf(
        "Upload HTTP status: %d\n",
        statusCode
    );

    Serial.println(response);

    http.end();

    return (
        statusCode >= 200 &&
        statusCode < 300
    );
}

// ==================================================
// 修改后立即显示，再同步
// ==================================================

bool synchronizeChange(
    int32_t previousLeft,
    int32_t previousRight)
{
    drawDashboard();

    drawStatus(
        "正在同步...",
        TFT_YELLOW
    );

    delay(20);

    lastUploadAttempt = millis();

    if (uploadCounters())
    {
        uploadPending = false;
        lastServerRefresh = millis();

        drawStatus(
            "同步成功",
            TFT_GREEN
        );

        return true;
    }

    leftCount = previousLeft;
    rightCount = previousRight;

    drawDashboard();

    drawStatus(
        "同步超时，已恢复",
        TFT_RED
    );

    uploadPending = true;
    lastUploadAttempt = millis();

    return false;
}

// ==================================================
// 加减人数
// ==================================================

void applyDelta(
    SelectedCounter target,
    int32_t delta)
{
    int32_t previousLeft =
        leftCount;

    int32_t previousRight =
        rightCount;

    int32_t& value =
        getCounter(target);

    if (
        delta > 0 &&
        value >= MAX_PER_MACHINE
    )
    {
        drawStatus(
            "当前机台已达20人",
            TFT_ORANGE
        );

        return;
    }

    if (
        delta < 0 &&
        value <= 0
    )
    {
        drawStatus(
            "人数不能小于0",
            TFT_ORANGE
        );

        return;
    }

    value += delta;

    if (value < 0)
    {
        value = 0;
    }

    if (value > MAX_PER_MACHINE)
    {
        value = MAX_PER_MACHINE;
    }

    synchronizeChange(
        previousLeft,
        previousRight
    );
}

// ==================================================
// 清空
// ==================================================

void clearSelectedCounter(
    SelectedCounter target)
{
    int32_t& value =
        getCounter(target);

    if (value == 0)
    {
        drawStatus(
            "当前项目已经为0",
            TFT_LIGHTGREY
        );

        return;
    }

    int32_t previousLeft =
        leftCount;

    int32_t previousRight =
        rightCount;

    value = 0;

    synchronizeChange(
        previousLeft,
        previousRight
    );
}

void clearAllCounters()
{
    if (
        leftCount == 0 &&
        rightCount == 0
    )
    {
        drawStatus(
            "全部项目已经为0",
            TFT_LIGHTGREY
        );

        return;
    }

    int32_t previousLeft =
        leftCount;

    int32_t previousRight =
        rightCount;

    leftCount = 0;
    rightCount = 0;

    synchronizeChange(
        previousLeft,
        previousRight
    );
}

// ==================================================
// 长按倒计时
// ==================================================

void drawHoldCountdown(
    uint32_t heldTime,
    int& lastRemaining)
{
    if (
        heldTime < COUNTDOWN_START_TIME ||
        heldTime >= LONG_PRESS_TIME
    )
    {
        return;
    }

    int remaining =
        (
            LONG_PRESS_TIME -
            heldTime +
            999
        ) / 1000;

    if (remaining == lastRemaining)
    {
        return;
    }

    lastRemaining = remaining;

    drawStatus(
        String("继续长按") +
            remaining +
            "秒清空",
        TFT_ORANGE
    );
}

// ==================================================
// 后台恢复同步
// ==================================================

void retryPendingUpload()
{
    if (
        !uploadPending ||
        WiFi.status() != WL_CONNECTED ||
        millis() - lastUploadAttempt < 5000
    )
    {
        return;
    }

    lastUploadAttempt = millis();

    drawStatus(
        "正在恢复同步...",
        TFT_YELLOW
    );

    if (uploadCounters())
    {
        uploadPending = false;
        lastServerRefresh = millis();

        drawStatus(
            "数据已重新同步",
            TFT_GREEN
        );
    }
    else
    {
        drawStatus(
            "网络异常，稍后重试",
            TFT_RED
        );
    }
}

// ==================================================
// 初始化
// ==================================================

void setup()
{
    auto cfg = M5.config();
    M5.begin(cfg);

    Serial.begin(115200);

    M5.Display.setRotation(0);
    M5.Display.setTextWrap(false);

    screenWidth =
        M5.Display.width();

    screenHeight =
        M5.Display.height();

    drawDashboard();

    drawStatus(
        "正在启动...",
        TFT_YELLOW
    );

    connectWiFi();

    if (WiFi.status() == WL_CONNECTED)
    {
        downloadCounters(true);
        lastServerRefresh = millis();
    }
}

// ==================================================
// 主循环
// ==================================================

void loop()
{
    M5.update();

    uint32_t now = millis();

    refreshBatteryDisplay();

    // ==================================================
    // 蓝键按下立即+1
    // ==================================================

    if (M5.BtnA.wasPressed())
    {
        blueHoldActive = true;
        blueLongHandled = false;
        blueHoldStarted = now;
        blueHoldTarget = selectedCounter;
        blueLastRemaining = -1;

        applyDelta(
            blueHoldTarget,
            1
        );

        M5.update();
        now = millis();
    }

    // ==================================================
    // 蓝键长按清空当前项目
    // ==================================================

    if (
        blueHoldActive &&
        M5.BtnA.isPressed() &&
        !blueLongHandled
    )
    {
        uint32_t heldTime =
            now - blueHoldStarted;

        drawHoldCountdown(
            heldTime,
            blueLastRemaining
        );

        if (heldTime >= LONG_PRESS_TIME)
        {
            blueLongHandled = true;

            clearSelectedCounter(
                blueHoldTarget
            );

            M5.update();
            now = millis();
        }
    }

    if (M5.BtnA.wasReleased())
    {
        uint32_t heldTime =
            blueHoldActive
                ? now - blueHoldStarted
                : 0;

        if (
            !blueLongHandled &&
            heldTime >= COUNTDOWN_START_TIME
        )
        {
            drawStatus(
                "已取消清空",
                TFT_LIGHTGREY
            );
        }

        blueHoldActive = false;
        blueLongHandled = false;
        blueLastRemaining = -1;
    }

    // ==================================================
    // 右键按下
    // ==================================================

    if (M5.BtnB.wasPressed())
    {
        sideHoldActive = true;
        sideLongHandled = false;
        sideHoldStarted = now;
        sideLastRemaining = -1;
    }

    // ==================================================
    // 右键长按清空全部
    // ==================================================

    if (
        sideHoldActive &&
        M5.BtnB.isPressed() &&
        !sideLongHandled
    )
    {
        uint32_t heldTime =
            now - sideHoldStarted;

        drawHoldCountdown(
            heldTime,
            sideLastRemaining
        );

        if (heldTime >= LONG_PRESS_TIME)
        {
            sideLongHandled = true;

            suppressSideClickUntil =
                now + 1000;

            clearAllCounters();

            M5.update();
            now = millis();
        }
    }

    bool sideClickAllowed =
        !sideLongHandled &&
        (
            (int32_t)(
                now -
                suppressSideClickUntil
            ) >= 0
        );

    // 右键双击-1
    if (
        sideClickAllowed &&
        M5.BtnB.wasDoubleClicked()
    )
    {
        applyDelta(
            selectedCounter,
            -1
        );
    }

    // 右键单击切换
    else if (
        sideClickAllowed &&
        M5.BtnB.wasSingleClicked()
    )
    {
        selectedCounter =
            selectedCounter == SELECT_LEFT
                ? SELECT_RIGHT
                : SELECT_LEFT;

        drawDashboard();

        drawStatus(
            String("已选择：") +
                getSelectedName(),
            TFT_CYAN
        );
    }

    if (M5.BtnB.wasReleased())
    {
        uint32_t heldTime =
            sideHoldActive
                ? now - sideHoldStarted
                : 0;

        if (sideLongHandled)
        {
            suppressSideClickUntil =
                now + 1000;
        }
        else if (
            heldTime >= COUNTDOWN_START_TIME
        )
        {
            drawStatus(
                "已取消清空",
                TFT_LIGHTGREY
            );
        }

        sideHoldActive = false;
        sideLongHandled = false;
        sideLastRemaining = -1;
    }

    // ==================================================
    // Wi-Fi断线后重新扫描并连接
    // ==================================================

    if (
        WiFi.status() != WL_CONNECTED &&
        now - lastReconnectAttempt >= 10000
    )
    {
        lastReconnectAttempt = now;

        drawStatus(
            "正在重新连接...",
            TFT_YELLOW
        );

        connectWiFi();

        if (WiFi.status() == WL_CONNECTED)
        {
            downloadCounters(true);
            lastServerRefresh = millis();
        }

        now = millis();
    }

    retryPendingUpload();

    now = millis();

    // ==================================================
    // 每10秒读取服务器，同时作为在线心跳
    // ==================================================

    if (
        WiFi.status() == WL_CONNECTED &&
        !uploadPending &&
        !blueHoldActive &&
        !sideHoldActive &&
        !M5.BtnA.isPressed() &&
        !M5.BtnB.isPressed() &&
        now - lastServerRefresh >=
            SERVER_REFRESH_INTERVAL
    )
    {
        lastServerRefresh = now;
        downloadCounters(false);
    }

    delay(10);
}
