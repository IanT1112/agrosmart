# AgroRiego Smart – Prototipo (Grupo 4, UPAO 2026)

Este prototipo de riego inteligente decide entre **REGAR, ESPERAR o DETENER** según:
- el cultivo y su fase de crecimiento;
- la humedad del suelo;
- la temperatura del suelo.

## Archivos

| Archivo | Qué es |
|---|---|
| `agroriego_esp32/agroriego_esp32.ino` | Firmware para ESP32. Lee los sensores, controla la bomba y muestra un panel web en el celular. |
| `simulador_agroriego.py` | Simulador en Python que compara AgroRiego con el riego por horario fijo. Sirve para la demo sin hardware. |

## 1. Simulador (sin hardware)

Requiere Python 3. No hay que instalar nada.

```bash
python simulador_agroriego.py
python simulador_agroriego.py --cultivo maiz --fase floracion --dias 45
python simulador_agroriego.py --cultivo arroz --fase macollamiento --csv resultados.csv
```

El simulador muestra las métricas del Lean Canvas para las dos estrategias:
- riegos activados y evitados;
- horas de bomba;
- % del tiempo en rango de humedad;
- horas con exceso de agua;
- agua usada.

## 2. Prototipo físico (ESP32)

### Materiales (aprox. S/ 80–120)

- ESP32 DevKit V1
- Sensor capacitivo de humedad de suelo v1.2
- Sensor DS18B20 sumergible y resistencia de 4.7 kΩ
- Módulo relé de 1 canal y una minibomba de 5 V (o electroválvula)
- Protoboard, cables y una fuente de 5 V

### Conexiones

| Componente | Pin ESP32 |
|---|---|
| Sensor de humedad AOUT | GPIO 34 (VCC a 3.3 V, GND a GND) |
| DS18B20 DATA | GPIO 4 (resistencia de 4.7 kΩ entre DATA y 3.3 V) |
| Relé IN | GPIO 26 (VCC a 5 V/VIN, GND a GND) |
| LED de estado | GPIO 2 (LED integrado) |

### Instalación

1. Instala el Arduino IDE. En *Preferencias → URLs adicionales* agrega
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`.
   Luego instala **esp32 by Espressif** desde el Gestor de tarjetas.
2. En el Gestor de librerías instala **OneWire** y **DallasTemperature**.
3. Edita `WIFI_SSID` y `WIFI_PASS` en el `.ino`. Si no hay WiFi, el ESP32 crea su propia red, `AgroRiego-Smart`, con clave `agroriego2026`.
4. Selecciona la placa **ESP32 Dev Module** y sube el programa.
5. Abre el Monitor Serie a 115200 baudios para ver la IP. Luego abre esa IP en el celular.

### Calibración del sensor (importante)

1. Abre el Monitor Serie con el sensor en el aire y anota la lectura. Ese valor va en `ADC_SECO`.
2. Mete el sensor en agua y anota la lectura. Ese valor va en `ADC_MOJADO`.
3. Lo ideal es repetir la calibración en el suelo real de la parcela.

## Lógica de decisión

1. Lectura inválida del sensor → **DETENER** y alerta de falla.
2. Humedad ≥ máximo + 3 → **DETENER** y alerta de exceso de agua.
3. Humedad ≥ objetivo → **DETENER** si la bomba está encendida; **ESPERAR** si está apagada.
4. Humedad < mínimo → **REGAR**. Con temperatura ≥ 30 °C, el mínimo sube 5 puntos para adelantar el riego.
5. Humedad entre el mínimo y el objetivo → si ya está regando, sigue hasta el objetivo; si no, **ESPERAR**.
6. Por seguridad, la bomba se apaga después de 3 h seguidas.

En el **modo asistido**, el sistema recomienda y el productor pulsa «Confirmar riego». En el **modo automático**, el sistema activa la bomba solo. El botón «Detener bomba» funciona siempre en los dos modos.

> Los rangos de humedad por cultivo y fase son **referenciales**. Hay que validarlos con un ingeniero agrónomo antes de usarlos en campo. Los resultados del simulador también son referenciales y no reemplazan las pruebas reales.
