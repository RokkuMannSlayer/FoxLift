package com.mycompany.foxlift;

import java.util.Locale;

public class CaracteristicasObjeto {

    private final double diametro;
    private final double peso;
    private final double redondez;
    private final double densidad;

    public CaracteristicasObjeto(double diametro, double peso, double redondez, double densidad) {
        this.diametro = sanitizarValor(diametro, 0.0, 100.0);
        this.peso = sanitizarValor(peso, 0.0, 100.0);
        this.redondez = sanitizarValor(redondez, 0.0, 1.5);
        this.densidad = sanitizarValor(densidad, 0.0, 5.0);
    }

    public static CaracteristicasObjeto canicaReferencia() {
        return new CaracteristicasObjeto(19.0, 5.8, 0.97, 0.95);
    }

    public static CaracteristicasObjeto obstaculoNoCanicaReferencia() {
        return new CaracteristicasObjeto(32.0, 16.0, 0.40, 0.35);
    }

    private double sanitizarValor(double valor, double min, double max) {
        if (!Double.isFinite(valor)) {
            return min;
        }
        return Math.max(min, Math.min(max, valor));
    }

    private double clamp01(double valor) {
        if (!Double.isFinite(valor)) {
            return 0.0;
        }
        return Math.max(0.0, Math.min(1.0, valor));
    }

    public double getDiametro() {
        return diametro;
    }

    public double getPeso() {
        return peso;
    }

    public double getRedondez() {
        return redondez;
    }

    public double getDensidad() {
        return densidad;
    }

    /**
     * Convierte las características a valores normalizados entre 0 y 1.
     */
    public double[] toInputVector() {
        return new double[]{
            clamp01((diametro - 3.0) / (35.0 - 3.0)),
            clamp01((peso - 0.5) / (25.0 - 0.5)),
            clamp01(redondez),
            clamp01(densidad / 2.0)
        };
    }

    @Override
    public String toString() {
        return String.format(
                Locale.US,
                "Diámetro: %.2f mm | Peso: %.2f g | Redondez: %.3f | Densidad: %.3f",
                diametro,
                peso,
                redondez,
                densidad
        );
    }
}