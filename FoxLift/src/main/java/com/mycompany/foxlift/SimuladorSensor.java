package com.mycompany.foxlift;

import java.io.IOException;
import java.io.PrintWriter;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.util.Locale;
import java.util.Random;

public class SimuladorSensor {

    private static final String HOST = "127.0.0.1";
    private static final int PUERTO = 5000;
    private static final int TIMEOUT_CONEXION_MS = 1500;
    private static final double DISTANCIA_DETECCION = 20.0;

    private final Random random;

    public SimuladorSensor() {
        this.random = new Random();
    }

    /**
     * Simula la distancia medida por el sensor (60% dentro del rango, 40% fuera).
     */
    public double medirDistancia() {
        if (random.nextDouble() < 0.60) {
            return 5.0 + random.nextDouble() * 15.0;
        }
        return 21.0 + random.nextDouble() * 79.0;
    }

    /**
     * Genera las características físicas del objeto detectado.
     */
    public CaracteristicasObjeto generarCaracteristicasObjeto() {
        if (random.nextDouble() < 0.60) {
            double diametro = 14.0 + random.nextDouble() * 10.0;
            double peso = 3.0 + random.nextDouble() * 5.0;
            double redondez = 0.92 + random.nextDouble() * 0.08;
            double densidad = 0.90 + random.nextDouble() * 0.10;
            return new CaracteristicasObjeto(diametro, peso, redondez, densidad);
        }

        double diametro = 5.0 + random.nextDouble() * 25.0;
        double peso = 1.0 + random.nextDouble() * 18.0;
        double redondez = 0.40 + random.nextDouble() * 0.45;
        double densidad = 0.20 + random.nextDouble() * 0.65;
        return new CaracteristicasObjeto(diametro, peso, redondez, densidad);
    }

    /**
     * Envía una medición al servidor TCP local.
     * Devuelve true si se envió correctamente o false si hubo error de conexión.
     */
    public boolean enviarMedicion() {
        double distancia = medirDistancia();
        CaracteristicasObjeto objeto = generarCaracteristicasObjeto();

        String mensaje = String.format(
                Locale.US,
                "DISTANCIA:%.2f;DIAMETRO:%.2f;PESO:%.2f;REDONDEZ:%.3f;DENSIDAD:%.3f",
                distancia,
                objeto.getDiametro(),
                objeto.getPeso(),
                objeto.getRedondez(),
                objeto.getDensidad()
        );

        try (Socket socket = new Socket()) {
            socket.connect(new InetSocketAddress(HOST, PUERTO), TIMEOUT_CONEXION_MS);
            socket.setSoTimeout(TIMEOUT_CONEXION_MS);

            try (PrintWriter salida = new PrintWriter(socket.getOutputStream(), true)) {
                salida.println(mensaje);
            }
            return true;
        } catch (IOException e) {
            System.out.println("Error del simulador TCP: " + e.getMessage());
            return false;
        }
    }

    public double getDistanciaDeteccion() {
        return DISTANCIA_DETECCION;
    }
}