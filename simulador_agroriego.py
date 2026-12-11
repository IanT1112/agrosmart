"""
AgroRiego Smart - Simulador del motor de decision (Grupo 4, UPAO 2026)

Simula una parcela durante N dias y compara dos estrategias:
  1) AgroRiego Smart: decide REGAR / ESPERAR / DETENER segun cultivo, fase,
     humedad y temperatura del suelo.
  2) Horario fijo: riega todos los dias a la misma hora (lo que hace hoy el productor).

Mide: agua usada, riegos activados/evitados, % de tiempo en rango de humedad
y alertas de exceso. Sirve para probar la hipotesis del proyecto:
"una regla manual simple que iguale al sistema contradice la hipotesis".

Uso:
    python simulador_agroriego.py                 (cebolla, desarrollo, 30 dias)
    python simulador_agroriego.py --cultivo maiz --fase floracion --dias 45
    python simulador_agroriego.py --csv resultados.csv

Solo usa la libreria estandar de Python 3.
NOTA: los rangos de humedad son REFERENCIALES y deben validarse con un agronomo.
"""

import argparse
import csv
import math
import random

# ---------------------------------------------------------------------------
# Perfiles hidricos por cultivo y fase: (humedad_min %, humedad_objetivo %, humedad_max %)
# Valores referenciales de humedad volumetrica relativa (0-100 %) del sensor.
# ---------------------------------------------------------------------------
PERFILES = {
    "arroz": {
        "establecimiento": (80, 90, 100),
        "macollamiento":   (75, 88, 100),
        "floracion":       (85, 95, 100),
        "maduracion":      (55, 65, 80),
    },
    "maiz": {
        "establecimiento": (55, 65, 80),
        "desarrollo":      (50, 62, 78),
        "floracion":       (60, 70, 82),
        "maduracion":      (40, 50, 70),
    },
    "cebolla": {
        "establecimiento": (60, 70, 82),
        "desarrollo":      (55, 65, 80),
        "bulbificacion":   (60, 70, 80),
        "maduracion":      (35, 45, 65),
    },
    "palta": {
        "brotacion":       (50, 60, 75),
        "floracion":       (55, 65, 75),
        "fructificacion":  (55, 65, 78),
        "cosecha":         (45, 55, 70),
    },
    "esparrago": {
        "establecimiento": (55, 65, 80),
        "desarrollo":      (50, 60, 75),
        "agoste":          (30, 40, 55),
        "cosecha":         (50, 60, 75),
    },
}

TEMP_CALOR = 30.0          # C: sobre esta temperatura se adelanta el riego
AJUSTE_CALOR = 5           # puntos de humedad que se suben al minimo con calor
MARGEN_EXCESO = 3          # puntos sobre el maximo para disparar alerta de exceso
MAX_HORAS_BOMBA = 3        # seguridad: maximo de horas seguidas regando


def decidir(cultivo, fase, humedad, temperatura, bomba_encendida):
    """Motor de decision de AgroRiego Smart.

    Devuelve (decision, motivo, alerta). decision en {"REGAR", "ESPERAR", "DETENER"}.
    """
    h_min, h_obj, h_max = PERFILES[cultivo][fase]

    # Sensor fuera de rango fisico -> por seguridad no regar
    if humedad is None or humedad < 0 or humedad > 100:
        return "DETENER", "Lectura de sensor invalida", "FALLA_SENSOR"

    if temperatura is not None and temperatura >= TEMP_CALOR:
        h_min = min(h_min + AJUSTE_CALOR, h_obj - 1)

    if humedad >= h_max + MARGEN_EXCESO:
        return "DETENER", f"Exceso de agua ({humedad:.0f}% > {h_max}%)", "EXCESO_AGUA"
    if humedad >= h_obj:
        if bomba_encendida:
            return "DETENER", f"Humedad objetivo alcanzada ({humedad:.0f}%)", None
        return "ESPERAR", f"Humedad suficiente ({humedad:.0f}%)", None
    if humedad < h_min:
        return "REGAR", f"Humedad baja ({humedad:.0f}% < {h_min}%)", None
    # Entre minimo y objetivo: histeresis
    if bomba_encendida:
        return "REGAR", f"Completando riego hasta {h_obj}%", None
    return "ESPERAR", f"Humedad en rango ({humedad:.0f}%)", None


# ---------------------------------------------------------------------------
# Modelo simple de parcela (horario)
# ---------------------------------------------------------------------------
class Parcela:
    def __init__(self, humedad_inicial, semilla):
        self.humedad = humedad_inicial
        self.rng = random.Random(semilla)

    def clima(self, hora_total):
        hora = hora_total % 24
        dia = hora_total // 24
        temp = 22 + 8 * math.sin((hora - 9) / 24 * 2 * math.pi) + self.rng.uniform(-1.5, 1.5)
        # lluvias ocasionales (costa norte: raras, mas en eventos El Nino)
        lluvia = 0.0
        rng_dia = random.Random(dia * 7919 + 13)
        if rng_dia.random() < 0.08 and 14 <= hora <= 17:
            lluvia = rng_dia.uniform(4, 10)  # puntos de humedad por hora
        return temp, lluvia

    def paso(self, temp, lluvia, regando):
        evap = 0.25 + max(0.0, temp - 18) * 0.05   # perdida por hora
        aporte_riego = 6.0 if regando else 0.0      # puntos de humedad por hora regando
        self.humedad += aporte_riego + lluvia - evap
        self.humedad = max(5.0, min(100.0, self.humedad))


def simular(cultivo, fase, dias, estrategia, semilla=42, hora_riego_fijo=6, horas_riego_fijo=2):
    parcela = Parcela(humedad_inicial=PERFILES[cultivo][fase][1], semilla=semilla)
    h_min, _, h_max = PERFILES[cultivo][fase]
    bomba = False
    horas_bomba = 0
    agua_horas = 0
    riegos = 0
    evitados = 0
    horas_en_rango = 0
    alertas_exceso = 0
    registro = []

    for t in range(dias * 24):
        temp, lluvia = parcela.clima(t)
        hora = t % 24

        if estrategia == "agroriego":
            decision, motivo, alerta = decidir(cultivo, fase, parcela.humedad, temp, bomba)
            if decision == "REGAR" and bomba and horas_bomba >= MAX_HORAS_BOMBA:
                decision, motivo = "DETENER", "Tiempo maximo de bomba alcanzado"
            nueva = decision == "REGAR"
            # a la hora del riego habitual, si el sistema no riega, cuenta como riego evitado
            if hora == hora_riego_fijo and not nueva and not bomba:
                evitados += 1
        else:  # horario fijo
            nueva = hora_riego_fijo <= hora < hora_riego_fijo + horas_riego_fijo
            decision = "REGAR" if nueva else "ESPERAR"
            motivo = "Horario fijo"

        if nueva and not bomba:
            riegos += 1
        horas_bomba = horas_bomba + 1 if nueva else 0
        bomba = nueva

        parcela.paso(temp, lluvia, bomba)
        if bomba:
            agua_horas += 1
        if h_min <= parcela.humedad <= h_max:
            horas_en_rango += 1
        if parcela.humedad >= h_max + MARGEN_EXCESO:
            alertas_exceso += 1   # horas con exceso de agua (AgroRiego lo alerta)

        registro.append({
            "dia": t // 24 + 1, "hora": hora, "estrategia": estrategia,
            "humedad": round(parcela.humedad, 1), "temperatura": round(temp, 1),
            "lluvia": round(lluvia, 1), "decision": decision, "motivo": motivo,
        })

    total = dias * 24
    return {
        "estrategia": estrategia,
        "horas_bomba": agua_horas,
        "riegos_activados": riegos,
        "riegos_evitados": evitados,
        "tiempo_en_rango_%": round(100 * horas_en_rango / total, 1),
        "horas_con_exceso": alertas_exceso,
    }, registro


def main():
    p = argparse.ArgumentParser(description="Simulador AgroRiego Smart")
    p.add_argument("--cultivo", default="cebolla", choices=PERFILES.keys())
    p.add_argument("--fase", default=None, help="fase del cultivo (ver PERFILES)")
    p.add_argument("--dias", type=int, default=30)
    p.add_argument("--caudal", type=float, default=2.0, help="m3 de agua por hora de bomba")
    p.add_argument("--csv", default=None, help="guardar registro horario en CSV")
    a = p.parse_args()

    fases = list(PERFILES[a.cultivo].keys())
    fase = a.fase or fases[1]
    if fase not in fases:
        p.error(f"Fase invalida para {a.cultivo}. Opciones: {', '.join(fases)}")

    r_ai, log_ai = simular(a.cultivo, fase, a.dias, "agroriego")
    r_fx, log_fx = simular(a.cultivo, fase, a.dias, "horario_fijo")

    print(f"\nAgroRiego Smart - simulacion de {a.dias} dias | cultivo: {a.cultivo} | fase: {fase}")
    print(f"Rango ideal de humedad: {PERFILES[a.cultivo][fase][0]}-{PERFILES[a.cultivo][fase][2]} %\n")
    print(f"{'Metrica':<24}{'AgroRiego':>12}{'Horario fijo':>14}")
    print("-" * 50)
    for clave in ["riegos_activados", "riegos_evitados", "horas_bomba", "tiempo_en_rango_%", "horas_con_exceso"]:
        print(f"{clave:<24}{r_ai[clave]:>12}{r_fx[clave]:>14}")
    agua_ai = r_ai["horas_bomba"] * a.caudal
    agua_fx = r_fx["horas_bomba"] * a.caudal
    print(f"{'agua_usada_m3':<24}{agua_ai:>12.1f}{agua_fx:>14.1f}")
    if agua_fx > 0:
        print(f"\nAhorro de agua estimado: {100 * (agua_fx - agua_ai) / agua_fx:.1f} %")
    print("(Resultados simulados: deben confirmarse con pruebas reales en campo.)\n")

    if a.csv:
        with open(a.csv, "w", newline="", encoding="utf-8") as f:
            w = csv.DictWriter(f, fieldnames=log_ai[0].keys())
            w.writeheader()
            w.writerows(log_ai + log_fx)
        print(f"Registro guardado en {a.csv}")


if __name__ == "__main__":
    main()
