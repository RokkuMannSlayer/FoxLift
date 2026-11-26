package com.mycompany.foxlift;

import com.fazecast.jSerialComm.SerialPort;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;

public class LectorBluetooth {

    private SerialPort puerto;
    private Thread hiloLectura;
    private volatile boolean conectado;
    private volatile boolean cierreSolicitado;

    private Consumer<String> receptorMensajes;
    private Consumer<String> receptorEstado;

    public static List<String> detectarPuertos() {
        List<String> puertos = new ArrayList<>();

        for (SerialPort p : SerialPort.getCommPorts()) {
            puertos.add(
                p.getSystemPortName() + " - " +
                p.getDescriptivePortName()
            );
        }

        return puertos;
    }

    public synchronized boolean iniciar(
            String nombrePuerto,
            Consumer<String> receptorMensajes,
            Consumer<String> receptorEstado) {

        if (conectado) {
            return true;
        }

        if (nombrePuerto == null || nombrePuerto.isBlank()) {
            notificarEstado("ERROR: Puerto Bluetooth no válido.");
            return false;
        }

        this.receptorMensajes = receptorMensajes;
        this.receptorEstado = receptorEstado;
        this.cierreSolicitado = false;

        puerto = SerialPort.getCommPort(nombrePuerto.trim());
        puerto.setComPortParameters(9600, 8, SerialPort.ONE_STOP_BIT, SerialPort.NO_PARITY);
        puerto.setComPortTimeouts(
            SerialPort.TIMEOUT_READ_SEMI_BLOCKING,
            0,
            0
        );

        if (!puerto.openPort()) {
            puerto = null;
            notificarEstado("ERROR: No se pudo abrir el puerto " + nombrePuerto + ".");
            return false;
        }

        conectado = true;
        notificarEstado("CONECTADO:" + puerto.getSystemPortName());

        hiloLectura = new Thread(() -> {
            try (BufferedReader entrada = new BufferedReader(
                    new InputStreamReader(
                        puerto.getInputStream(),
                        StandardCharsets.US_ASCII
                    ))) {

                String linea;
                while (conectado && !cierreSolicitado && (linea = entrada.readLine()) != null) {
                    String limpia = linea.trim();
                    if (!limpia.isEmpty() && this.receptorMensajes != null) {
                        this.receptorMensajes.accept(limpia);
                    }
                }

            } catch (Exception e) {
                String msg = e.getMessage() != null ? e.getMessage() : "";
                boolean esTimeout = msg.toLowerCase().contains("timed out");
                if (!esTimeout && conectado && !cierreSolicitado) {
                    notificarEstado("DESCONECTADO_INESPERADO:" + msg);
                }
            } finally {
                boolean caidaInesperada = conectado && !cierreSolicitado;
                conectado = false;

                if (puerto != null && puerto.isOpen()) {
                    try {
                        puerto.closePort();
                    } catch (Exception ignored) {
                    }
                }
                puerto = null;

                if (caidaInesperada) {
                    notificarEstado("DESCONECTADO_INESPERADO:Enlace perdido.");
                } else {
                    notificarEstado("DESCONECTADO");
                }
            }
        }, "Lector-Bluetooth");

        hiloLectura.setDaemon(true);
        hiloLectura.start();

        return true;
    }

    public synchronized boolean enviar(String comando) {
        if (!conectado || puerto == null || !puerto.isOpen() || comando == null) {
            return false;
        }

        String limpio = comando.trim();
        if (limpio.isEmpty()) {
            return false;
        }

        byte[] datos = (limpio + "\n").getBytes(StandardCharsets.US_ASCII);
        int enviados = puerto.writeBytes(datos, datos.length);

        return enviados == datos.length;
    }

    public boolean estaConectado() {
        return conectado && puerto != null && puerto.isOpen();
    }

    public void detener() {
        SerialPort puertoActual;
        Thread hiloActual;

        synchronized (this) {
            if (!conectado && puerto == null) {
                return;
            }
            cierreSolicitado = true;
            conectado = false;
            puertoActual = puerto;
            hiloActual = hiloLectura;
            puerto = null;
        }

        if (puertoActual != null && puertoActual.isOpen()) {
            try {
                puertoActual.closePort();
            } catch (Exception ignored) {
            }
        }

        if (hiloActual != null && hiloActual != Thread.currentThread()) {
            try {
                hiloActual.join(500);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        }
    }

    private void notificarEstado(String estado) {
        if (receptorEstado != null) {
            receptorEstado.accept(estado);
        }
    }
}