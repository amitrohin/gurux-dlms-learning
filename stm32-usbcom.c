/* [XXX] Это не пример из книги - это вывод ИИ (не проверенный).
 *
 * Чтобы плата Blue Pill превратилась для компьютера в обычный COM-порт, на
 * уровне микроконтроллера не нужно настраивать пины GPIO вручную — как только
 * вы включаете аппаратный контроллер USB, он сам перехватывает управление
 * ножками PA11 (D-) и PA12 (D+).
 * 
 * Вся магия происходит на уровне дескрипторов (паспорта устройства, который
 * плата отдает ПК при подключении) и конечных точек (Endpoints) — виртуальных
 * «труб», по которым бегают байты.
 * 
 * 1. Принцип работы: что настраивается и почему
 * 
 * Чтобы операционная система (Linux/Windows/macOS) без сторонних драйверов
 * создала /dev/ttyACM0 (или COMx), микроконтроллер при подключении по USB
 * должен сообщить ей три вещи:
 * 
 * 1. Паспорт устройства (Device & Config Descriptors): плата говорит
 * компьютеру: «Мой класс — USB_CLASS_CDC (Communications Device Class)». ОС
 * видит этот код и автоматически загружает свой стандартный драйвер
 * виртуального COM-порта.
 * 
 * 2. Два интерфейса и три конечные точки (Endpoints): • Интерфейс 0
 * (Управление) + Endpoint 0x83 (Interrupt IN): нужен формально по стандарту
 * (через него ПК пытается задать скорость бодрейта или сигналы DTR/RTS, на
 * которые нам в виртуальном порту всё равно, но мы должны вежливо ответить
 * «ОК»).  • Интерфейс 1 (Данные) + Endpoint 0x01 (Bulk OUT): труба, через
 * которую ПК шлёт байты в плату (когда вы печатаете в терминале).  • Endpoint
 * 0x82 (Bulk IN): труба, через которую плата шлёт байты в ПК (когда вы
 * отвечаете из кода).
 * 
 * 3. Тактирование ровно 48 МГц: контроллер USB в STM32F103 требует строгую
 * частоту 48 МГц, которая получается только от внешнего кварца 8 МГц через PLL
 * (72 МГц ядро / 1.5 = 48 МГц USB).
 * 
 * 
 * Пример на libopencm3.  Этот код без FreeRTOS-CLI (и даже без лишних
 * зависимостей) поднимает виртуальный COM-порт и возвращает обратно в терминал
 * всё, что вы в него отправите, добавляя префикс Echo: .
 * 
 * Как это работает по шагам:
 * 
 * 1. Инициализация: После вызова usbd_init() драйвер USB включает внутренний
 * приёмопередатчик STM32. На пине PA12 (D+) через внешний подтягивающий
 * резистор на плате появляется напряжение 3.3 В — по этому сигналу компьютер
 * понимает, что в разъём воткнули устройство.
 * 
 * 2. Знакомство (Enumeration): Компьютер сам опрашивает плату, забирает
 * структуру dev_descr и config, видит USB_CLASS_CDC и создаёт в системе
 * виртуальный порт /dev/ttyACM0 (или COMx).
 * 
 * 3. Чтение данных: Вы открываете порт в терминале (например, picocom
 * /dev/ttyACM0) и нажимаете клавишу A. Компьютер отправляет пакет в точку
 * 0x01, срабатывает прерывание usb_lp_can_rx0_isr(), и libopencm3 вызывает
 * вашу функцию cdcacm_data_rx_cb(). В ней вы забираете байты функцией
 * usbd_ep_read_packet().
 * 
 * 4. Запись данных: Чтобы отправить текст в компьютер из любого места
 * программы, вы вызываете usbd_ep_write_packet(usbd_dev, 0x82, "Hello\r\n",
 * 7). Важный нюанс: за один вызов этой функции можно отправить не более 64
 * байт (размер буфера точки wMaxPacketSize), а если буфер ещё занят прошлым
 * пакетом, функция вернёт 0 (тогда нужно чуть подождать и повторить отправку).
 *
 * [!] Обычно при соединении двух устройств CTS (вход) одного устройства
 * соединяется с RTS (выход) другого. Когда входной буфер переполнен, RTS равен
 * 1. Когда входной буфер снова получает место для данных, RTS становится
 * равным 0. CTS проверяется перед отправкой данных. Если CTS равен 1, значит,
 * у удаленного устройства RTS равен 1, т. е. оно не готово принять данные.
 *
 * [!] В стандартном протоколе UART/USART данные передаются в обратном порядке
 * (LSB first — начиная с младшего бита, с 0-го по 7-й), независимо от того,
 * Little-Endian или Big-Endian ваш процессор.
 */

#include <stdlib.h>
#include <string.h>
#include <libopencm3/stm32/rcc.h>
#include <libopencm3/stm32/gpio.h>
#include <libopencm3/cm3/nvic.h>
#include <libopencm3/usb/usbd.h>
#include <libopencm3/usb/cdc.h>

static usbd_device *usbd_dev;
static uint8_t usbd_control_buffer[128]; // Буфер для служебного обмена при подключении к ПК

/* ================= 1. ПАСПОРТ УСТРОЙСТВА (ДЕСКРИПТОРЫ) ================= */

static const struct usb_device_descriptor dev_descr = {
    .bLength = USB_DT_DEVICE_SIZE,
    .bDescriptorType = USB_DT_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = USB_CLASS_CDC, // Говорим ОС: "Я — COM-порт!"
    .bDeviceSubClass = 0,
    .bDeviceProtocol = 0,
    .bMaxPacketSize0 = 64,
    .idVendor = 0x0483,            // VID от STMicroelectronics
    .idProduct = 0x5740,           // PID для Virtual COM Port
    .bcdDevice = 0x0200,
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 3,
    .bNumConfigurations = 1,
};

/* Служебная конечная точка (требуется стандартом CDC) */
static const struct usb_endpoint_descriptor comm_endp[] = {{
    .bLength = USB_DT_ENDPOINT_SIZE,
    .bDescriptorType = USB_DT_ENDPOINT,
    .bEndpointAddress = 0x83,
    .bmAttributes = USB_ENDPOINT_ATTR_INTERRUPT,
    .wMaxPacketSize = 16,
    .bInterval = 255,
}};

/* Рабочие конечные точки для приёма (0x01) и отправки (0x82) данных */
static const struct usb_endpoint_descriptor data_endp[] = {{
    .bLength = USB_DT_ENDPOINT_SIZE,
    .bDescriptorType = USB_DT_ENDPOINT,
    .bEndpointAddress = 0x01, // OUT: данные от ПК к МК
    .bmAttributes = USB_ENDPOINT_ATTR_BULK,
    .wMaxPacketSize = 64,
    .bInterval = 1,
}, {
    .bLength = USB_DT_ENDPOINT_SIZE,
    .bDescriptorType = USB_DT_ENDPOINT,
    .bEndpointAddress = 0x82, // IN: данные от МК к ПК
    .bmAttributes = USB_ENDPOINT_ATTR_BULK,
    .wMaxPacketSize = 64,
    .bInterval = 1,
}};

/* Обязательные заголовки стандарта CDC ACM */
static const struct {
    struct usb_cdc_header_descriptor header;
    struct usb_cdc_call_management_descriptor call_mgmt;
    struct usb_cdc_acm_descriptor acm;
    struct usb_cdc_union_descriptor cdc_union;
} __attribute__((packed)) cdcacm_functional_descriptors = {
    .header = {
        .bFunctionLength = sizeof(struct usb_cdc_header_descriptor),
        .bDescriptorType = CS_INTERFACE,
        .bDescriptorSubtype = USB_CDC_TYPE_HEADER,
        .bcdCDC = 0x0110,
    },
    .call_mgmt = {
        .bFunctionLength = sizeof(struct usb_cdc_call_management_descriptor),
        .bDescriptorType = CS_INTERFACE,
        .bDescriptorSubtype = USB_CDC_TYPE_CALL_MANAGEMENT,
        .bmCapabilities = 0,
        .bDataInterface = 1,
    },
    .acm = {
        .bFunctionLength = sizeof(struct usb_cdc_acm_descriptor),
        .bDescriptorType = CS_INTERFACE,
        .bDescriptorSubtype = USB_CDC_TYPE_ACM,
        .bmCapabilities = 0,
    },
    .cdc_union = {
        .bFunctionLength = sizeof(struct usb_cdc_union_descriptor),
        .bDescriptorType = CS_INTERFACE,
        .bDescriptorSubtype = USB_CDC_TYPE_UNION,
        .bControlInterface = 0,
        .bSubordinateInterface0 = 1,
    }
};

static const struct usb_interface_descriptor comm_iface[] = {{
    .bLength = USB_DT_INTERFACE_SIZE,
    .bDescriptorType = USB_DT_INTERFACE,
    .bInterfaceNumber = 0,
    .bAlternateSetting = 0,
    .bNumEndpoints = 1,
    .bInterfaceClass = USB_CLASS_CDC,
    .bInterfaceSubClass = USB_CDC_SUBCLASS_ACM,
    .bInterfaceProtocol = USB_CDC_PROTOCOL_AT,
    .endpoint = comm_endp,
    .extra = &cdcacm_functional_descriptors,
    .extralen = sizeof(cdcacm_functional_descriptors)
}};

static const struct usb_interface_descriptor data_iface[] = {{
    .bLength = USB_DT_INTERFACE_SIZE,
    .bDescriptorType = USB_DT_INTERFACE,
    .bInterfaceNumber = 1,
    .bAlternateSetting = 0,
    .bNumEndpoints = 2,
    .bInterfaceClass = USB_CLASS_DC_DATA,
    .endpoint = data_endp,
}};

static const struct usb_interface ifaces[] = {
    { .num_altsetting = 1, .altsetting = comm_iface },
    { .num_altsetting = 1, .altsetting = data_iface }
};

static const struct usb_config_descriptor config = {
    .bLength = USB_DT_CONFIGURATION_SIZE,
    .bDescriptorType = USB_DT_CONFIGURATION,
    .bNumInterfaces = 2,
    .bConfigurationValue = 1,
    .bmAttributes = 0x80,
    .bMaxPower = 0x32, // Запрашиваем до 100 мА от порта ПК
    .interface = ifaces,
};

static const char *usb_strings[] = { "MyBoard", "BluePill VCP", "12345" };

/* ================= 2. ЧТЕНИЕ И ЗАПИСЬ ДАННЫХ ================= */

/* Эта функция вызывается САМА, когда компьютер прислал данные в COM-порт */
static void cdcacm_data_rx_cb(usbd_device *dev, uint8_t ep) {
    (void)ep;
    char rx_buf[64];

    /* 1. Читаем пришедший пакет из конечной точки 0x01 */
    int len = usbd_ep_read_packet(dev, 0x01, rx_buf, sizeof(rx_buf));

    if (len > 0) {
        /* 2. Пишем ответ обратно в компьютер через конечную точку 0x82 */
        usbd_ep_write_packet(dev, 0x82, "Echo: ", 6);
        usbd_ep_write_packet(dev, 0x82, rx_buf, len);
    }
}

/* Обработка служебных запросов ПК (настройка бодрейта, открытие/закрытие порта) */
static enum usbd_request_return_codes cdcacm_control_request(
    usbd_device *dev, struct usb_setup_data *req, uint8_t **buf, uint16_t *len,
    void (**complete)(usbd_device *dev, struct usb_setup_data *req)) {
    (void)complete; (void)buf; (void)dev;
    switch (req->bRequest) {
        case USB_CDC_REQ_SET_CONTROL_LINE_STATE: // ПК открыл/закрыл порт
            return USBD_REQ_HANDLED;
        case USB_CDC_REQ_SET_LINE_CODING:        // ПК задал скорость (например, 115200)
            if (*len < sizeof(struct usb_cdc_line_coding)) return USBD_REQ_NOTSUPP;
            return USBD_REQ_HANDLED;
    }
    return USBD_REQ_NOTSUPP;
}

/* Настройка конечных точек в момент, когда ПК распознал плату */
static void cdcacm_set_config(usbd_device *dev, uint16_t wValue) {
    (void)wValue;
    usbd_ep_setup(dev, 0x01, USB_ENDPOINT_ATTR_BULK, 64, cdcacm_data_rx_cb); // Привязываем коллбэк чтения!
    usbd_ep_setup(dev, 0x82, USB_ENDPOINT_ATTR_BULK, 64, NULL);
    usbd_ep_setup(dev, 0x83, USB_ENDPOINT_ATTR_INTERRUPT, 16, NULL);

    usbd_register_control_callback(
        dev,
        USB_REQ_TYPE_CLASS | USB_REQ_TYPE_INTERFACE,
        USB_REQ_TYPE_TYPE | USB_REQ_TYPE_RECIPIENT,
        cdcacm_control_request);
}

/* Прерывание контроллера USB: передаём управление в библиотеку libopencm3 */
void usb_lp_can_rx0_isr(void) {
    usbd_poll(usbd_dev);
}

/* ================= 3. ЗАПУСК ЖЕЛЕЗА ================= */

int main(void) {
    /* Шаг 1: Настраиваем тактирование 72 МГц (из них аппаратно получатся 48 МГц для USB) */
    rcc_clock_setup_pll(&rcc_hse_configs[RCC_CLOCK_HSE8_72MHZ]);

    /* Шаг 2: Включаем тактирование порта A и самого блока USB */
    rcc_periph_clock_enable(RCC_GPIOA);
    rcc_periph_clock_enable(RCC_USB);

    /* Шаг 3: Трюк для Blue Pill — дёргаем пин PA12 (D+) в ноль на пару миллисекунд,
       чтобы ПК увидел "переподключение" кабеля сразу после прошивки */
    gpio_set_mode(GPIOA, GPIO_MODE_OUTPUT_2_MHZ, GPIO_CNF_OUTPUT_PUSHPULL, GPIO12);
    gpio_clear(GPIOA, GPIO12);
    for (volatile int i = 0; i < 80000; i++);
    gpio_set_mode(GPIOA, GPIO_MODE_INPUT, GPIO_CNF_INPUT_FLOAT, GPIO12);

    /* Шаг 4: Инициализируем USB-стек (пины PA11 и PA12 пеÑµходят под контроль USB) */
    usbd_dev = usbd_init(&st_usbfs_v1_usb_driver, &dev_descr, &config,
                         usb_strings, 3, usbd_control_buffer, sizeof(usbd_control_buffer));
    usbd_register_set_config_callback(usbd_dev, cdcacm_set_config);

    /* Шаг 5: Разрешаем прерывания USB */
    nvic_enable_irq(NVIC_USB_LP_CAN_RX0_IRQ);

    /* В основном цикле можно заниматься своими делами или запустить FreeRTOS */
    while (1) {
        __asm__("nop");
    }
}

